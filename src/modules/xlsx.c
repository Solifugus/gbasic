/* xlsx module — Office Open XML workbooks (docs/xlsx_design.md).
 *
 * Included into src/eval.c as a single translation unit, following
 * modules/xml.c and modules/rowmodel.c, so it can use the runtime's value
 * constructors and error reporting directly.
 *
 * STAGE 1 (this file, so far): the ZIP container, the PART TREE, and a
 * read-only workbook handle. Cells and the formula engine come next.
 *
 * WHY A PART TREE AND NOT A CELL DUMP (§13.A). The destination is round-trip:
 * read a workbook, change some cells, write it back without destroying the
 * charts, pivot tables, conditional formatting and macros we do not model. That
 * is only possible if the reader keeps EVERYTHING — so every part is retained
 * verbatim as raw decompressed bytes, whether or not we understand it, and the
 * modelled view is built alongside rather than instead. Discarding a part here
 * would be discovered much later, when write silently produced a lesser file.
 *
 * This is also why libxlsxwriter was rejected: it generates new workbooks and
 * cannot edit an existing one, so it can only ever emit what it knows about.
 *
 * DEPENDENCIES. zlib for inflate; the ZIP container itself is implemented here
 * (§13.B). libxml2 for the XML parts, via the same dependency the xml module
 * already uses. Both are optional at build time and the module degrades to a
 * clean runtime error, per the project convention.
 */

#if HAVE_ZLIB
#include <zlib.h>
#endif

/* ---------------------------------------------------------------- the parts
 *
 * A part is one entry in the ZIP: its name, and its DECOMPRESSED bytes. Bytes
 * are held rather than re-read on demand because a workbook is small relative
 * to memory (a 100 MB xlsx is a monster) and because write has to re-emit
 * untouched parts exactly, which is simplest when they never left. */
typedef struct {
    char *name;
    unsigned char *data;
    size_t length;
    int modelled;        /* 1 once something has interpreted it; diagnostic only */
} XlsxPart;

typedef struct {
    char *name;          /* the user-visible sheet name */
    char *part;          /* the part path backing it, e.g. xl/worksheets/sheet1.xml */
    char *rel_id;        /* r:id linking workbook.xml to the rels */
} XlsxSheet;

/* A DEFINED NAME: `EffDt` standing for N!$B$1, `TaxRate` for 0.05, `Holidays`
 * for a whole range. Stored as the refersTo TEXT, not a resolved value,
 * because resolution must happen at the LEXER -- a name for a range has to
 * arrive at an argument collector as REF COLON REF so it flattens in arg
 * context, which no single value can express. */
typedef struct {
    char *name;
    char *refers;        /* the refersTo text, any leading '=' stripped */
    long local_sheet;    /* sheet index the name is scoped to; -1 = global */
} XlsxDefinedName;

struct XlsxWorkbook {
    size_t ref_count;
    char *path;
    XlsxPart *parts;
    size_t part_count;
    XlsxSheet *sheets;
    size_t sheet_count;
    char **shared;       /* the shared-string table, resolved */
    size_t shared_count;
    XlsxDefinedName *defined;
    size_t defined_count;
    /* number formats (G13), read from xl/styles.xml on first use */
    int styles_loaded;
    int date1904;
    long *xf_fmt;        /* cellXfs, in order: each style's numFmtId */
    size_t xf_count;
    long *fmt_ids;       /* numFmts: the workbook's own codes */
    char **fmt_codes;
    size_t fmt_count;
};

typedef struct XlsxWorkbook XlsxWorkbook;

static Value xlsx_raise(const char *message) {
    runtime_error_raise(message, 7001, "xlsx");
    return value_null();
}

#if HAVE_ZLIB && HAVE_LIBXML2

/* ------------------------------------------------------------ ZIP container
 *
 * Only what an .xlsx actually needs: the End of Central Directory record, the
 * central directory it points at, and stored/deflated entries. Encryption,
 * spanning and ZIP64 beyond the 4 GB boundary are not supported and say so
 * rather than misreading.
 *
 * Reading the CENTRAL DIRECTORY rather than walking local headers is
 * deliberate: local headers may carry zeroed sizes with the real values in a
 * trailing data descriptor, and the central directory is the authoritative
 * index in every case. */

static unsigned xlsx_u16(const unsigned char *p) {
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static unsigned long xlsx_u32(const unsigned char *p) {
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* Inflate `in` (raw deflate, no zlib header — which is what ZIP stores) into a
 * buffer of exactly `out_len` bytes. Returns NULL on failure. */
static unsigned char *xlsx_inflate(const unsigned char *in, size_t in_len, size_t out_len) {
    unsigned char *out = malloc(out_len ? out_len : 1);
    if (!out) {
        abort();
    }
    z_stream zs;
    memset(&zs, 0, sizeof zs);
    /* -MAX_WBITS selects RAW deflate: ZIP entries have no zlib wrapper. */
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
        free(out);
        return NULL;
    }
    zs.next_in = (Bytef *)in;
    zs.avail_in = (uInt)in_len;
    zs.next_out = out;
    zs.avail_out = (uInt)out_len;
    int rc = inflate(&zs, Z_FINISH);
    inflateEnd(&zs);
    if (rc != Z_STREAM_END || zs.total_out != out_len) {
        free(out);
        return NULL;
    }
    return out;
}

/* Locate the End of Central Directory record by scanning backwards for its
 * signature. The comment field is variable-length, so there is no fixed offset;
 * the scan is bounded by the maximum comment size (64 KB) plus the record. */
static long xlsx_find_eocd(const unsigned char *buf, size_t len) {
    if (len < 22) {
        return -1;
    }
    size_t max_back = 22 + 65535;
    if (max_back > len) {
        max_back = len;
    }
    for (size_t back = 22; back <= max_back; back++) {
        const unsigned char *p = buf + (len - back);
        if (p[0] == 0x50 && p[1] == 0x4b && p[2] == 0x05 && p[3] == 0x06) {
            return (long)(len - back);
        }
    }
    return -1;
}

static void xlsx_parts_free(XlsxPart *parts, size_t count) {
    for (size_t i = 0; i < count; i++) {
        free(parts[i].name);
        free(parts[i].data);
    }
    free(parts);
}

/* Read every entry of the ZIP at `buf` into a part array. Returns 1 on success;
 * on failure sets *err to a static message and leaves nothing allocated. */
static int xlsx_read_container(const unsigned char *buf, size_t len,
                               XlsxPart **out_parts, size_t *out_count,
                               const char **err) {
    *err = NULL;
    long eocd = xlsx_find_eocd(buf, len);
    if (eocd < 0) {
        *err = "xlsx: not a ZIP container (no end-of-central-directory record)";
        return 0;
    }
    const unsigned char *e = buf + eocd;
    unsigned entries = xlsx_u16(e + 10);
    unsigned long cd_size = xlsx_u32(e + 12);
    unsigned long cd_off = xlsx_u32(e + 16);

    if (cd_off == 0xFFFFFFFFUL || cd_size == 0xFFFFFFFFUL || entries == 0xFFFFU) {
        *err = "xlsx: ZIP64 containers are not supported";
        return 0;
    }
    if ((size_t)cd_off + (size_t)cd_size > len) {
        *err = "xlsx: central directory runs past the end of the file";
        return 0;
    }

    XlsxPart *parts = calloc(entries ? entries : 1, sizeof(XlsxPart));
    if (!parts) {
        abort();
    }
    size_t count = 0;
    const unsigned char *p = buf + cd_off;
    const unsigned char *cd_end = p + cd_size;

    for (unsigned i = 0; i < entries; i++) {
        if (p + 46 > cd_end) {
            xlsx_parts_free(parts, count);
            *err = "xlsx: truncated central directory";
            return 0;
        }
        if (!(p[0] == 0x50 && p[1] == 0x4b && p[2] == 0x01 && p[3] == 0x02)) {
            xlsx_parts_free(parts, count);
            *err = "xlsx: bad central directory signature";
            return 0;
        }
        unsigned flags = xlsx_u16(p + 8);
        unsigned method = xlsx_u16(p + 10);
        unsigned long comp_size = xlsx_u32(p + 20);
        unsigned long uncomp_size = xlsx_u32(p + 24);
        unsigned name_len = xlsx_u16(p + 28);
        unsigned extra_len = xlsx_u16(p + 30);
        unsigned comment_len = xlsx_u16(p + 32);
        unsigned long local_off = xlsx_u32(p + 42);
        const unsigned char *name = p + 46;

        if (flags & 0x0001) {
            xlsx_parts_free(parts, count);
            *err = "xlsx: encrypted workbooks are not supported";
            return 0;
        }
        if (method != 0 && method != 8) {
            xlsx_parts_free(parts, count);
            *err = "xlsx: unsupported ZIP compression method (only store and deflate)";
            return 0;
        }

        /* The local header's name and extra fields may differ in LENGTH from
         * the central directory's, so the data offset must be computed from the
         * local header itself rather than assumed. */
        if ((size_t)local_off + 30 > len) {
            xlsx_parts_free(parts, count);
            *err = "xlsx: local header offset past end of file";
            return 0;
        }
        const unsigned char *lh = buf + local_off;
        if (!(lh[0] == 0x50 && lh[1] == 0x4b && lh[2] == 0x03 && lh[3] == 0x04)) {
            xlsx_parts_free(parts, count);
            *err = "xlsx: bad local header signature";
            return 0;
        }
        size_t data_off = (size_t)local_off + 30 + xlsx_u16(lh + 26) + xlsx_u16(lh + 28);
        if (data_off + comp_size > len) {
            xlsx_parts_free(parts, count);
            *err = "xlsx: entry data runs past the end of the file";
            return 0;
        }

        unsigned char *data = NULL;
        if (method == 0) {
            if (comp_size != uncomp_size) {
                xlsx_parts_free(parts, count);
                *err = "xlsx: stored entry with mismatched sizes";
                return 0;
            }
            data = malloc(uncomp_size ? uncomp_size : 1);
            if (!data) {
                abort();
            }
            memcpy(data, buf + data_off, uncomp_size);
        } else {
            data = xlsx_inflate(buf + data_off, comp_size, uncomp_size);
            if (!data) {
                xlsx_parts_free(parts, count);
                *err = "xlsx: a compressed entry could not be inflated";
                return 0;
            }
        }

        parts[count].name = malloc(name_len + 1);
        if (!parts[count].name) {
            abort();
        }
        memcpy(parts[count].name, name, name_len);
        parts[count].name[name_len] = '\0';
        parts[count].data = data;
        parts[count].length = (size_t)uncomp_size;
        parts[count].modelled = 0;
        count++;

        p += 46 + name_len + extra_len + comment_len;
    }

    *out_parts = parts;
    *out_count = count;
    return 1;
}

static XlsxPart *xlsx_find_part(XlsxWorkbook *wb, const char *name) {
    for (size_t i = 0; i < wb->part_count; i++) {
        if (strcmp(wb->parts[i].name, name) == 0) {
            return &wb->parts[i];
        }
    }
    return NULL;
}

/* ------------------------------------------------------------- XML helpers */

/* Parse one retained part's bytes as XML. The part stays owned by the
 * workbook; the document is the caller's to free. */
static xmlDocPtr xlsx_parse_part(XlsxPart *part) {
    if (!part) {
        return NULL;
    }
    part->modelled = 1;
    return xmlReadMemory((const char *)part->data, (int)part->length,
                         "part.xml", NULL,
                         XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
}

static char *xlsx_prop(xmlNodePtr node, const char *name) {
    xmlChar *v = xmlGetProp(node, (const xmlChar *)name);
    if (!v) {
        return NULL;
    }
    char *out = copy_string((const char *)v);
    xmlFree(v);
    return out;
}

static int xlsx_is(xmlNodePtr n, const char *name) {
    return n && n->type == XML_ELEMENT_NODE && n->name &&
           strcmp((const char *)n->name, name) == 0;
}

/* Concatenated text of an element's descendants, honouring <t> runs. Used for
 * shared strings, where a single entry may be split across formatting runs. */
static void xlsx_collect_text(xmlNodePtr node, char **buf, size_t *len, size_t *cap) {
    for (xmlNodePtr c = node ? node->children : NULL; c; c = c->next) {
        if (c->type == XML_TEXT_NODE || c->type == XML_CDATA_SECTION_NODE) {
            if (!c->content) {
                continue;
            }
            size_t add = strlen((const char *)c->content);
            if (*len + add + 1 > *cap) {
                *cap = (*cap ? *cap * 2 : 64);
                while (*len + add + 1 > *cap) {
                    *cap *= 2;
                }
                char *g = realloc(*buf, *cap);
                if (!g) {
                    abort();
                }
                *buf = g;
            }
            memcpy(*buf + *len, c->content, add);
            *len += add;
            (*buf)[*len] = '\0';
        }
        xlsx_collect_text(c, buf, len, cap);
    }
}

static char *xlsx_text_of(xmlNodePtr node) {
    char *buf = NULL;
    size_t len = 0, cap = 0;
    xlsx_collect_text(node, &buf, &len, &cap);
    if (!buf) {
        buf = copy_string("");
    }
    return buf;
}

/* --------------------------------------------------------- workbook parsing
 *
 * Sheet order and names come from xl/workbook.xml; the part backing each sheet
 * comes from the relationship id, resolved through xl/_rels/workbook.xml.rels.
 * Sheet NAME cannot be used to guess the part path — Excel writes sheet1.xml,
 * sheet2.xml in creation order, which need not match tab order, and a renamed
 * or deleted sheet breaks the correspondence entirely. */
static void xlsx_load_sheets(XlsxWorkbook *wb) {
    XlsxPart *wbp = xlsx_find_part(wb, "xl/workbook.xml");
    XlsxPart *relp = xlsx_find_part(wb, "xl/_rels/workbook.xml.rels");
    if (!wbp) {
        return;
    }
    xmlDocPtr wdoc = xlsx_parse_part(wbp);
    if (!wdoc) {
        return;
    }

    /* rel id -> target, for the workbook's own relationships. */
    char **rel_ids = NULL;
    char **rel_targets = NULL;
    size_t rel_count = 0;
    if (relp) {
        xmlDocPtr rdoc = xlsx_parse_part(relp);
        if (rdoc) {
            xmlNodePtr root = xmlDocGetRootElement(rdoc);
            for (xmlNodePtr n = root ? root->children : NULL; n; n = n->next) {
                if (!xlsx_is(n, "Relationship")) {
                    continue;
                }
                char *id = xlsx_prop(n, "Id");
                char *tgt = xlsx_prop(n, "Target");
                if (id && tgt) {
                    rel_ids = realloc(rel_ids, (rel_count + 1) * sizeof(char *));
                    rel_targets = realloc(rel_targets, (rel_count + 1) * sizeof(char *));
                    if (!rel_ids || !rel_targets) {
                        abort();
                    }
                    rel_ids[rel_count] = id;
                    rel_targets[rel_count] = tgt;
                    rel_count++;
                } else {
                    free(id);
                    free(tgt);
                }
            }
            xmlFreeDoc(rdoc);
        }
    }

    xmlNodePtr root = xmlDocGetRootElement(wdoc);
    for (xmlNodePtr n = root ? root->children : NULL; n; n = n->next) {
        if (xlsx_is(n, "definedNames")) {
            for (xmlNodePtr dn = n->children; dn; dn = dn->next) {
                if (!xlsx_is(dn, "definedName")) {
                    continue;
                }
                char *nm = xlsx_prop(dn, "name");
                char *ls = xlsx_prop(dn, "localSheetId");
                char *txt = xlsx_text_of(dn);
                /* refersTo is stored without a leading '=', but a tolerant
                 * skip costs nothing if a writer included one. */
                const char *body = txt;
                while (*body == '=' || *body == ' ') body++;
                if (nm && *nm && *body) {
                    wb->defined = realloc(wb->defined,
                                          (wb->defined_count + 1) * sizeof *wb->defined);
                    if (!wb->defined) {
                        abort();
                    }
                    wb->defined[wb->defined_count].name = nm;
                    wb->defined[wb->defined_count].refers = copy_string(body);
                    wb->defined[wb->defined_count].local_sheet = ls ? strtol(ls, NULL, 10) : -1;
                    wb->defined_count++;
                } else {
                    free(nm);
                }
                free(ls);
                free(txt);
            }
            continue;
        }
        if (!xlsx_is(n, "sheets")) {
            continue;
        }
        for (xmlNodePtr sh = n->children; sh; sh = sh->next) {
            if (!xlsx_is(sh, "sheet")) {
                continue;
            }
            char *name = xlsx_prop(sh, "name");
            char *rid = xlsx_prop(sh, "id");   /* r:id, namespace-stripped by libxml2 prop lookup */
            if (!rid) {
                rid = xlsx_prop(sh, "r:id");
            }
            char *target = NULL;
            for (size_t i = 0; i < rel_count; i++) {
                if (rid && strcmp(rel_ids[i], rid) == 0) {
                    target = copy_string(rel_targets[i]);
                    break;
                }
            }
            /* Relationship targets in xl/_rels are relative to xl/. */
            char *part_path = NULL;
            if (target) {
                size_t need = strlen("xl/") + strlen(target) + 1;
                part_path = malloc(need);
                if (!part_path) {
                    abort();
                }
                snprintf(part_path, need, "xl/%s", target);
                free(target);
            }
            wb->sheets = realloc(wb->sheets, (wb->sheet_count + 1) * sizeof(XlsxSheet));
            if (!wb->sheets) {
                abort();
            }
            wb->sheets[wb->sheet_count].name = name ? name : copy_string("");
            wb->sheets[wb->sheet_count].part = part_path;
            wb->sheets[wb->sheet_count].rel_id = rid;
            wb->sheet_count++;
        }
    }

    for (size_t i = 0; i < rel_count; i++) {
        free(rel_ids[i]);
        free(rel_targets[i]);
    }
    free(rel_ids);
    free(rel_targets);
    xmlFreeDoc(wdoc);
}

/* The shared-string table. Most text in a sheet is a numeric index into this,
 * so it has to be resolved before any cell can be read. */
static void xlsx_load_shared(XlsxWorkbook *wb) {
    XlsxPart *p = xlsx_find_part(wb, "xl/sharedStrings.xml");
    if (!p) {
        return;
    }
    xmlDocPtr doc = xlsx_parse_part(p);
    if (!doc) {
        return;
    }
    xmlNodePtr root = xmlDocGetRootElement(doc);
    for (xmlNodePtr n = root ? root->children : NULL; n; n = n->next) {
        if (!xlsx_is(n, "si")) {
            continue;
        }
        char *text = xlsx_text_of(n);
        wb->shared = realloc(wb->shared, (wb->shared_count + 1) * sizeof(char *));
        if (!wb->shared) {
            abort();
        }
        wb->shared[wb->shared_count++] = text;
    }
    xmlFreeDoc(doc);
}

/* ------------------------------------------------------------------- cells
 *
 * A sheet is SPARSE: <sheetData> lists only rows that have content, and each
 * row only the cells that do. That is modelled faithfully rather than expanded
 * into a dense grid — a sheet whose used range is A1:Z100000 but which holds
 * two hundred values should cost two hundred cells, not two million.
 *
 * A cell carries FOUR things and the reader keeps all of them (§13.A): the
 * cached value, the formula text if any, the value's type, and the style index.
 * Dropping the formula would make recalculation impossible later; dropping the
 * style index would lose the number format, which is the only thing
 * distinguishing a date from the number 45000. */

/* "AB12" -> column 27 (0-based), row 12 (1-based). Returns 0 if malformed. */
static int xlsx_parse_ref(const char *ref, long *col, long *row) {
    if (!ref || !*ref) {
        return 0;
    }
    long c = 0;
    const char *p = ref;
    while (*p >= 'A' && *p <= 'Z') {
        c = c * 26 + (*p - 'A' + 1);
        p++;
    }
    if (c == 0 || *p < '0' || *p > '9') {
        return 0;
    }
    long r = 0;
    while (*p >= '0' && *p <= '9') {
        r = r * 10 + (*p - '0');
        p++;
    }
    if (*p != '\0') {
        return 0;
    }
    *col = c - 1;
    *row = r;
    return 1;
}

/* Build the gBASIC record for one <c> element. Returns a record value. */
/* Defined with the rest of the shared-formula machinery, further down; used
 * here by the cell-record path, which is earlier in the file. */
static char *xlsx_translate_formula(const char *src, long drow, long dcol);

/* The shared-formula master table for one sheet: si -> text and anchor cell.
 * Collected in a pre-pass because the reading paths need it before they reach
 * the continuations, and a master may in principle follow one. Full rationale
 * on xlsx_translate_formula. */
/* WHOLE NUMBERS ARE EXACT (gap G15 from the gBASIC books). `<v>42</v>` came
 * back inexact, as did row numbers and check's counts, so G-SQL refused them
 * for an integer column, where number("42") and decode answer exact. The rule
 * is decode's: digits that fit 64 bits are exact; a fraction or an exponent is
 * not. A computed value that is whole and within 2^53 is exact too, since a
 * double holds it exactly. */
static Value xlsx_num(double d) {
    if (d == floor(d) && fabs(d) <= 9007199254740992.0) {
        return value_number_exact((long long)d);
    }
    return value_number(d);
}

/* Whether recalculation CHANGED a number: whether what the save writes, the
 * value to Excel's 15 significant digits, differs. `!=` on the doubles counted
 * E14*F14 = 3663.2000000000003 against its cached 3663.2 as a change, which
 * the save then wrote back as 3663.2: `changed` ran one high on the book's
 * workbook before any edit (gap G16 from the gBASIC books). */
static int xlsx_num_differs(double a, double b) {
    char x[40], y[40];
    snprintf(x, sizeof x, "%.15g", a);
    snprintf(y, sizeof y, "%.15g", b);
    return strcmp(x, y) != 0;
}

/* A rebuilt part keeps the original's bytes OUTSIDE its elements (gap G17
 * from the gBASIC books): libxml writes "\n" after the XML declaration, where
 * Excel writes "\r\n", and adds a newline after the root's closing tag, which
 * Excel does not. Neither is content, but a program checking that nothing
 * outside the cells changed saw both. So the space between the declaration
 * and the root, and after the root, is the original's. */
static void xlsx_part_replace(XlsxPart *sp, const char *dumped, size_t n) {
    const char *old = (const char *)sp->data;
    size_t on = sp->length;
    /* the dump's declaration, its root, and its end */
    const char *decl_end = n > 5 && memcmp(dumped, "<?xml", 5) == 0 ? strstr(dumped, "?>") : NULL;
    size_t body_at = 0, body_end = n;
    if (decl_end) {
        body_at = (size_t)(decl_end - dumped) + 2;
        while (body_at < n && (dumped[body_at] == '\n' || dumped[body_at] == '\r' || dumped[body_at] == ' ')) body_at++;
    }
    while (body_end > body_at && (dumped[body_end - 1] == '\n' || dumped[body_end - 1] == '\r' ||
                                  dumped[body_end - 1] == ' ' || dumped[body_end - 1] == '\t')) body_end--;
    /* the original's spacing around its root */
    const char *gap = "", *tail = "";
    size_t gap_n = 0, tail_n = 0;
    if (old && on > 5 && memcmp(old, "<?xml", 5) == 0) {
        const char *oe = NULL;
        for (size_t i = 0; i + 1 < on; i++) {
            if (old[i] == '?' && old[i + 1] == '>') { oe = old + i + 2; break; }
        }
        if (oe) {
            gap = oe;
            while ((size_t)(gap + gap_n - old) < on && (gap[gap_n] == '\n' || gap[gap_n] == '\r' || gap[gap_n] == ' '))
                gap_n++;
        }
    }
    if (old) {
        size_t e = on;
        while (e > 0 && (old[e - 1] == '\n' || old[e - 1] == '\r' || old[e - 1] == ' ' || old[e - 1] == '\t')) e--;
        tail = old + e;
        tail_n = on - e;
    }
    size_t len = (decl_end ? body_at - 0 : 0);
    size_t decl_n = decl_end ? (size_t)(decl_end - dumped) + 2 : 0;
    len = decl_n + (decl_end ? gap_n : 0) + (body_end - body_at) + tail_n;
    unsigned char *out = malloc(len ? len : 1);
    if (!out) abort();
    size_t at = 0;
    memcpy(out + at, dumped, decl_n); at += decl_n;
    if (decl_end) { memcpy(out + at, gap, gap_n); at += gap_n; }
    memcpy(out + at, dumped + body_at, body_end - body_at); at += body_end - body_at;
    memcpy(out + at, tail, tail_n); at += tail_n;
    free(sp->data);
    sp->data = out;
    sp->length = at;
}

/* WHETHER THE WHOLE TEXT IS A NUMBER as a spreadsheet stores one: an optional
 * sign, digits, an optional fraction, an optional exponent, and NOTHING AFTER
 * IT. `strtod` answers how far it got and nobody asked, so `1,250.5` -- a
 * thousands separator added to the STORED value, not to its display format --
 * converted as 1, and a ledger amount lost 1249.5 of itself in silence. It
 * also accepts `inf`, `nan` and hexadecimal, none of which a spreadsheet
 * stores, so the shape is checked here rather than by reading an endptr. */
static int xlsx_num_shape(const char *t) {
    const char *p = t;
    if (*p == '-' || *p == '+') p++;
    size_t whole = strspn(p, "0123456789");
    p += whole;
    size_t frac = 0;
    if (*p == '.') {
        p++;
        frac = strspn(p, "0123456789");
        p += frac;
    }
    if (!whole && !frac) {
        return 0;
    }
    if (*p == 'e' || *p == 'E') {
        p++;
        if (*p == '-' || *p == '+') p++;
        size_t ex = strspn(p, "0123456789");
        if (!ex) {
            return 0;
        }
        p += ex;
    }
    return *p == '\0';
}

/* A number cell's stored text. UNREADABLE TEXT IS `unknown`, which is what a
 * number cell with no stored value at all already answers -- the one thing it
 * must not be is a number nobody wrote. */
static Value xlsx_num_text(const char *t) {
    if (!xlsx_num_shape(t)) {
        return value_unknown();
    }
    const char *p = t;
    if (*p == '-' || *p == '+') p++;
    if (*p && strspn(p, "0123456789") == strlen(p) && strlen(p) <= 18) {
        return value_number_exact(strtoll(t, NULL, 10));
    }
    return value_number(strtod(t, NULL));
}

/* A shared-string index, or -1 for text that is not one. `strtol` read `x` as
 * 0, which is IN RANGE, so the cell answered with entry zero -- in
 * examples/fixtures/xlsx/basic.xlsx, the header "Account" in a data row. An
 * index that is not a number is now treated exactly as one past the end is. */
static long xlsx_shared_index(const char *t) {
    if (!t || !*t || strspn(t, "0123456789") != strlen(t)) {
        return -1;
    }
    return strtol(t, NULL, 10);
}

typedef struct { long si; char *text; long row, col; } XlsxSharedMaster;
typedef struct { XlsxSharedMaster *items; size_t count; } XlsxShared;

static void xlsx_shared_collect(xmlNodePtr root, XlsxShared *sh) {
    sh->items = NULL; sh->count = 0;
    size_t cap = 0;
    for (xmlNodePtr n = root ? root->children : NULL; n; n = n->next) {
        if (!xlsx_is(n, "sheetData")) continue;
        for (xmlNodePtr r = n->children; r; r = r->next) {
            if (!xlsx_is(r, "row")) continue;
            for (xmlNodePtr c = r->children; c; c = c->next) {
                if (!xlsx_is(c, "c")) continue;
                for (xmlNodePtr k = c->children; k; k = k->next) {
                    if (!xlsx_is(k, "f")) continue;
                    char *ft = xlsx_prop(k, "t");
                    if (!ft || strcmp(ft, "shared") != 0) { free(ft); continue; }
                    free(ft);
                    char *txt = xlsx_text_of(k);
                    char *si = xlsx_prop(k, "si");
                    char *cref = xlsx_prop(c, "r");
                    long col = 0, row = 0;
                    if (txt && *txt && si && cref && xlsx_parse_ref(cref, &col, &row)) {
                        if (sh->count == cap) {
                            cap = cap ? cap * 2 : 32;
                            XlsxSharedMaster *g = realloc(sh->items, cap * sizeof *g);
                            if (!g) abort();
                            sh->items = g;
                        }
                        sh->items[sh->count].si = strtol(si, NULL, 10);
                        sh->items[sh->count].text = txt;
                        sh->items[sh->count].row = row;
                        sh->items[sh->count].col = col;
                        sh->count++;
                        txt = NULL;               /* ownership moved */
                    }
                    free(txt); free(si); free(cref);
                }
            }
        }
    }
}

static void xlsx_shared_free(XlsxShared *sh) {
    for (size_t i = 0; i < sh->count; i++) free(sh->items[i].text);
    free(sh->items);
    sh->items = NULL; sh->count = 0;
}

static const XlsxSharedMaster *xlsx_shared_find(const XlsxShared *sh, long si) {
    for (size_t i = 0; i < sh->count; i++) if (sh->items[i].si == si) return &sh->items[i];
    return NULL;
}

/* ------------------------------------------------------- number formats (G13)
 *
 * A date is a number in a cell; only the cell's NUMBER FORMAT says it is one
 * (gap G13 from the gBASIC books, where every date arrived as a serial and the
 * book's reader decoded xl/styles.xml itself, seventy lines of it). So the
 * styles part is read once: each cell style (cellXfs, in order) names a format
 * id, ids below 164 are Excel's built-in formats, and the rest are the
 * workbook's own (numFmts). The format code then classifies the number:
 *
 *   date      day, month or year parts and no time parts     a gBASIC date
 *   datetime  both                                           a datetime, to the second
 *   time      time parts only                                a time of day
 *   duration  an elapsed part, [h] [m] or [s]                a duration
 *   percent   a % outside quotes                             the number, as stored
 *   number    anything else                                  the number
 *
 * The serial counts days from the workbook's epoch: 1899-12-30 in the 1900
 * system, with Excel's phantom 1900-02-29 at serial 60 (which no date holds,
 * so that cell stays a number), or 1904-01-01 when workbookPr says date1904.
 * The serial itself stays on the record, so nothing is lost by the reading. */

typedef enum { XF_NUMBER, XF_DATE, XF_DATETIME, XF_TIME, XF_DURATION, XF_PERCENT } XlsxFmtClass;

static const char *xlsx_builtin_format(long id) {
    switch (id) {
    case 0: return "General";
    case 1: return "0";
    case 2: return "0.00";
    case 3: return "#,##0";
    case 4: return "#,##0.00";
    case 9: return "0%";
    case 10: return "0.00%";
    case 11: return "0.00E+00";
    case 12: return "# ?/?";
    case 13: return "# ?\?/??";
    case 14: return "mm-dd-yy";
    case 15: return "d-mmm-yy";
    case 16: return "d-mmm";
    case 17: return "mmm-yy";
    case 18: return "h:mm AM/PM";
    case 19: return "h:mm:ss AM/PM";
    case 20: return "h:mm";
    case 21: return "h:mm:ss";
    case 22: return "m/d/yy h:mm";
    case 37: return "#,##0 ;(#,##0)";
    case 38: return "#,##0 ;[Red](#,##0)";
    case 39: return "#,##0.00;(#,##0.00)";
    case 40: return "#,##0.00;[Red](#,##0.00)";
    case 45: return "mm:ss";
    case 46: return "[h]:mm:ss";
    case 47: return "mmss.0";
    case 48: return "##0.0E+0";
    case 49: return "@";
    default:
        /* 27-36 and 50-58 are East Asian locale dates, whose codes the file
         * does not carry; they are dates whatever the locale writes */
        if ((id >= 27 && id <= 36) || (id >= 50 && id <= 58)) return "yyyy-mm-dd";
        return NULL;
    }
}

static void xlsx_load_styles(XlsxWorkbook *wb) {
    if (wb->styles_loaded) {
        return;
    }
    wb->styles_loaded = 1;
    XlsxPart *wbp = xlsx_find_part(wb, "xl/workbook.xml");
    if (wbp) {
        xmlDocPtr doc = xlsx_parse_part(wbp);
        xmlNodePtr root = doc ? xmlDocGetRootElement(doc) : NULL;
        for (xmlNodePtr n = root ? root->children : NULL; n; n = n->next) {
            if (xlsx_is(n, "workbookPr")) {
                char *d = xlsx_prop(n, "date1904");
                wb->date1904 = d && (strcmp(d, "1") == 0 || strcmp(d, "true") == 0);
                free(d);
            }
        }
        if (doc) xmlFreeDoc(doc);
    }
    XlsxPart *sp = xlsx_find_part(wb, "xl/styles.xml");
    xmlDocPtr doc = sp ? xlsx_parse_part(sp) : NULL;
    xmlNodePtr root = doc ? xmlDocGetRootElement(doc) : NULL;
    for (xmlNodePtr n = root ? root->children : NULL; n; n = n->next) {
        if (xlsx_is(n, "numFmts")) {
            for (xmlNodePtr f = n->children; f; f = f->next) {
                if (!xlsx_is(f, "numFmt")) continue;
                char *id = xlsx_prop(f, "numFmtId"), *code = xlsx_prop(f, "formatCode");
                if (id && code) {
                    long *ids = realloc(wb->fmt_ids, (wb->fmt_count + 1) * sizeof *ids);
                    char **codes = realloc(wb->fmt_codes, (wb->fmt_count + 1) * sizeof *codes);
                    if (!ids || !codes) abort();
                    wb->fmt_ids = ids;
                    wb->fmt_codes = codes;
                    wb->fmt_ids[wb->fmt_count] = strtol(id, NULL, 10);
                    wb->fmt_codes[wb->fmt_count] = code;
                    code = NULL;
                    wb->fmt_count++;
                }
                free(id);
                free(code);
            }
        } else if (xlsx_is(n, "cellXfs")) {
            for (xmlNodePtr x = n->children; x; x = x->next) {
                if (!xlsx_is(x, "xf")) continue;
                char *id = xlsx_prop(x, "numFmtId");
                long *g = realloc(wb->xf_fmt, (wb->xf_count + 1) * sizeof *g);
                if (!g) abort();
                wb->xf_fmt = g;
                wb->xf_fmt[wb->xf_count++] = id ? strtol(id, NULL, 10) : 0;
                free(id);
            }
        }
    }
    if (doc) xmlFreeDoc(doc);
}

/* The format code and id a cell style names: "General" and 0 when the style
 * is out of range or the id is one neither table holds. */
static const char *xlsx_style_format(XlsxWorkbook *wb, long style, long *id_out) {
    xlsx_load_styles(wb);
    long id = style >= 0 && (size_t)style < wb->xf_count ? wb->xf_fmt[style] : 0;
    *id_out = id;
    for (size_t i = 0; i < wb->fmt_count; i++) {
        if (wb->fmt_ids[i] == id) return wb->fmt_codes[i];
    }
    const char *b = xlsx_builtin_format(id);
    return b ? b : "General";
}

/* What a format code says the number is. Only the first section counts (the
 * positive one); quoted text, escapes, fills, padding and bracketed colours,
 * conditions and locales are skipped. `m` is minutes after an h or before an
 * s, months otherwise, as Excel reads it. */
static XlsxFmtClass xlsx_classify_format(const char *code) {
    if (!code) return XF_NUMBER;
    int date = 0, time = 0, elapsed = 0, percent = 0;
    char last = 0;              /* the last date/time letter seen: y d h s m */
    size_t n = strlen(code);
    if (n == 7 && strncasecmp(code, "general", 7) == 0) return XF_NUMBER;
    for (size_t i = 0; i < n; i++) {
        char ch = code[i];
        if (ch == ';') break;
        if (ch == '"') {
            i++;
            while (i < n && code[i] != '"') i++;
            continue;
        }
        if (ch == '\\' || ch == '_' || ch == '*') { i++; continue; }
        if (ch == '[') {
            size_t j = i + 1;
            while (j < n && code[j] != ']') j++;
            size_t len = j - i - 1;
            int all_hms = len > 0;
            for (size_t k = i + 1; k < j; k++) {
                char c = (char)tolower((unsigned char)code[k]);
                if (c != 'h' && c != 'm' && c != 's') all_hms = 0;
            }
            if (all_hms) elapsed = 1;
            i = j;
            continue;
        }
        if (ch == '%') { percent = 1; continue; }
        if ((ch == 'A' || ch == 'a') && (strncasecmp(code + i, "am/pm", 5) == 0)) { time = 1; i += 4; continue; }
        if ((ch == 'A' || ch == 'a') && (strncasecmp(code + i, "a/p", 3) == 0)) { time = 1; i += 2; continue; }
        char c = (char)tolower((unsigned char)ch);
        if (c == 'y' || c == 'd') { date = 1; last = c; continue; }
        if (c == 'h' || c == 's') { time = 1; last = c; continue; }
        if (c == 'm') {
            size_t j = i;
            while (j < n && tolower((unsigned char)code[j]) == 'm') j++;
            /* look ahead past separators for an s */
            size_t k = j;
            while (k < n && strchr(":. ", code[k])) k++;
            int before_s = k < n && tolower((unsigned char)code[k]) == 's';
            if ((last == 'h' || before_s) && j - i <= 2) time = 1;
            else date = 1;
            last = 'm';
            i = j - 1;
            continue;
        }
    }
    if (elapsed) return XF_DURATION;
    if (date && time) return XF_DATETIME;
    if (date) return XF_DATE;
    if (time) return XF_TIME;
    if (percent) return XF_PERCENT;
    return XF_NUMBER;
}

/* days since 1970-01-01 -> y/m/d (Howard Hinnant's civil_from_days) */
static void xlsx_civil(long long z, int *y, int *m, int *d) {
    z += 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    long long doe = z - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long yy = yoe + era * 400;
    long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long long mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yy + (*m <= 2));
}

/* The value a number formatted as `cls` stands for, and its kind's name; 0
 * when the number cannot be one (a negative date, the phantom 1900-02-29),
 * which leaves the cell a plain number. */
static int xlsx_typed_value(XlsxWorkbook *wb, double serial, XlsxFmtClass cls, Value *out, const char **kind) {
    if (cls == XF_PERCENT) {
        *out = xlsx_num(serial);
        *kind = "percent";
        return 1;
    }
    if (cls == XF_DURATION) {
        double secs = serial * 86400.0;
        long long s = (long long)llround(secs);
        Duration du = {0};
        du.hours = (int)(s / 3600);
        du.minutes = (int)((s / 60) % 60);
        du.seconds = (int)(s % 60);
        *out = value_duration(du);
        *kind = "duration";
        return 1;
    }
    if (cls == XF_TIME) {
        if (serial < 0) return 0;
        long long s = (long long)llround((serial - floor(serial)) * 86400.0) % 86400;
        DateTime dt = {0};
        dt.time_only = 1;
        dt.hour = (int)(s / 3600);
        dt.minute = (int)((s / 60) % 60);
        dt.second = (int)(s % 60);
        dt.precision = PREC_SECOND;
        *out = value_datetime(dt);
        *kind = "time";
        return 1;
    }
    if (cls != XF_DATE && cls != XF_DATETIME) return 0;
    if (serial < 1 && !wb->date1904) return 0;
    if (serial < 0) return 0;
    long long day = (long long)floor(serial);
    long long secs = (long long)llround((serial - (double)day) * 86400.0);
    if (secs >= 86400) { day++; secs -= 86400; }
    long long epoch;    /* the serial-0 day, as days since 1970-01-01 */
    if (wb->date1904) {
        epoch = -24107;                       /* 1904-01-01 */
    } else if (day >= 61) {
        epoch = -25569;                       /* 1899-12-30 */
    } else if (day == 60) {
        return 0;                             /* Excel's 1900-02-29, which never was */
    } else {
        epoch = -25568;                       /* 1899-12-31: before the phantom day */
    }
    DateTime dt = {0};
    xlsx_civil(epoch + day, &dt.year, &dt.month, &dt.day);
    if (cls == XF_DATE) {
        dt.precision = PREC_DAY;
        *kind = "date";
    } else {
        dt.hour = (int)(secs / 3600);
        dt.minute = (int)((secs / 60) % 60);
        dt.second = (int)(secs % 60);
        dt.precision = PREC_SECOND;
        *kind = "datetime";
    }
    *out = value_datetime(dt);
    return 1;
}

static Value xlsx_cell_record(XlsxWorkbook *wb, xmlNodePtr c, const XlsxShared *shared) {
    char *ref = xlsx_prop(c, "r");
    char *type = xlsx_prop(c, "t");
    char *style = xlsx_prop(c, "s");

    char *formula = NULL;
    char *vtext = NULL;
    char *inline_text = NULL;
    long shared_si = -1;
    for (xmlNodePtr k = c->children; k; k = k->next) {
        if (xlsx_is(k, "f")) {
            formula = xlsx_text_of(k);
            char *ft = xlsx_prop(k, "t");
            if (ft && strcmp(ft, "shared") == 0) {
                char *si = xlsx_prop(k, "si");
                if (si) shared_si = strtol(si, NULL, 10);
                free(si);
            }
            free(ft);
        } else if (xlsx_is(k, "v")) {
            vtext = xlsx_text_of(k);
        } else if (xlsx_is(k, "is")) {
            inline_text = xlsx_text_of(k);
        }
    }
    /* A shared-formula CONTINUATION carries an empty <f/>. Report the formula
     * it actually stands for, translated to this cell, so that what a caller
     * reads back matches what xlsx.evaluate computes -- the two disagreeing
     * would be worse than either being wrong alone. */
    if (formula && !*formula) { free(formula); formula = NULL; }
    if (!formula && shared_si >= 0 && shared && ref) {
        const XlsxSharedMaster *m = xlsx_shared_find(shared, shared_si);
        long col = 0, row = 0;
        if (m && xlsx_parse_ref(ref, &col, &row)) {
            formula = xlsx_translate_formula(m->text, row - m->row, col - m->col);
        }
    }

    /* The `t` attribute names the CACHED VALUE's type, not the cell's format.
     * Absent means number, which is also what a date is stored as — the style's
     * number format is the only thing that distinguishes them, so the style
     * index is preserved for the styles pass rather than guessed at here. */
    const char *kind = "number";
    Value val = value_unknown();
    if (type && strcmp(type, "s") == 0) {
        kind = "text";
        long idx = xlsx_shared_index(vtext);
        if (idx >= 0 && (size_t)idx < wb->shared_count) {
            val = value_string(wb->shared[idx]);
        } else {
            val = value_unknown();
            kind = "text";
        }
    } else if (type && strcmp(type, "inlineStr") == 0) {
        kind = "text";
        val = value_string(inline_text ? inline_text : "");
    } else if (type && strcmp(type, "str") == 0) {
        kind = "text";
        val = value_string(vtext ? vtext : "");
    } else if (type && strcmp(type, "b") == 0) {
        kind = "boolean";
        val = value_bool(vtext && strcmp(vtext, "0") != 0);
    } else if (type && strcmp(type, "e") == 0) {
        /* An Excel error (#DIV/0!, #N/A). Kept as its literal text under its own
         * kind: it is neither a number nor a string, and flattening it to either
         * would let a spreadsheet error silently become data. */
        kind = "error";
        val = value_string(vtext ? vtext : "#ERROR");
    } else {
        kind = "number";
        if (vtext) {
            val = xlsx_num_text(vtext);
        }
    }
    long style_n = style ? strtol(style, NULL, 10) : 0, format_id = 0;
    const char *format = xlsx_style_format(wb, style_n, &format_id);
    Value serial = value_unknown();
    /* ...and a cell whose text is not a number is not given a DATE either: the
     * format would otherwise turn the fabricated prefix into an instant. */
    if (strcmp(kind, "number") == 0 && vtext && xlsx_num_shape(vtext)) {
        Value typed;
        const char *tk = NULL;
        double num = strtod(vtext, NULL);
        if (xlsx_typed_value(wb, num, xlsx_classify_format(format), &typed, &tk)) {
            serial = val;
            val = typed;
            kind = tk;
        } else {
            serial = value_copy(val);
        }
    }

    RecordField *fields = calloc(8, sizeof(RecordField));
    if (!fields) {
        abort();
    }
    fields[0].name = field_name_new("ref");
    fields[0].value = cell_alloc();
    *fields[0].value = value_string(ref ? ref : "");
    fields[1].name = field_name_new("value");
    fields[1].value = cell_alloc();
    *fields[1].value = val;
    fields[2].name = field_name_new("kind");
    fields[2].value = cell_alloc();
    *fields[2].value = value_string(kind);
    fields[3].name = field_name_new("formula");
    fields[3].value = cell_alloc();
    *fields[3].value = formula ? value_string(formula) : value_unknown();
    fields[4].name = field_name_new("style");
    fields[4].value = cell_alloc();
    *fields[4].value = style ? xlsx_num_text(style) : value_number_exact(0);
    fields[5].name = field_name_new("format");
    fields[5].value = cell_alloc();
    *fields[5].value = value_string(format);
    fields[6].name = field_name_new("format_id");
    fields[6].value = cell_alloc();
    *fields[6].value = value_number_exact(format_id);
    fields[7].name = field_name_new("serial");
    fields[7].value = cell_alloc();
    *fields[7].value = serial;

    free(ref);
    free(type);
    free(style);
    free(formula);
    free(vtext);
    free(inline_text);
    return value_record(fields, 8);
}

/* ------------------------------------------------------------- ZIP writing
 *
 * The counterpart to the reader, and the reason the part tree exists. An
 * UNTOUCHED part is written from the bytes we read, never regenerated — so
 * charts, pivot tables, conditional formatting, VBA and anything else we do not
 * model survive a round trip exactly. Only parts marked dirty are rebuilt.
 *
 * The output is a fresh ZIP rather than an in-place edit: entry offsets shift
 * when any part changes size, so rewriting the container is both simpler and
 * safer than patching it. Compression level and ordering may therefore differ
 * from the input — what must not differ is any part's CONTENT. */

typedef struct {
    unsigned char *data;
    size_t len;
    size_t cap;
} XlsxBuf;

static void xlsx_buf_put(XlsxBuf *b, const void *bytes, size_t n) {
    if (b->len + n > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 4096;
        while (cap < b->len + n) {
            cap *= 2;
        }
        unsigned char *g = realloc(b->data, cap);
        if (!g) {
            abort();
        }
        b->data = g;
        b->cap = cap;
    }
    memcpy(b->data + b->len, bytes, n);
    b->len += n;
}

static void xlsx_put16(XlsxBuf *b, unsigned v) {
    unsigned char t[2] = { (unsigned char)(v & 0xff), (unsigned char)((v >> 8) & 0xff) };
    xlsx_buf_put(b, t, 2);
}

static void xlsx_put32(XlsxBuf *b, unsigned long v) {
    unsigned char t[4] = { (unsigned char)(v & 0xff), (unsigned char)((v >> 8) & 0xff),
                           (unsigned char)((v >> 16) & 0xff), (unsigned char)((v >> 24) & 0xff) };
    xlsx_buf_put(b, t, 4);
}

/* Raw deflate, matching what the reader expects (no zlib wrapper). Falls back
 * to STORED when compression would not shrink the part, which is both smaller
 * and what real producers do for tiny entries. */
static unsigned char *xlsx_deflate(const unsigned char *in, size_t in_len,
                                   size_t *out_len, int *stored) {
    *stored = 0;
    uLongf bound = compressBound((uLong)in_len) + 64;
    unsigned char *out = malloc(bound ? bound : 1);
    if (!out) {
        abort();
    }
    z_stream zs;
    memset(&zs, 0, sizeof zs);
    if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8,
                     Z_DEFAULT_STRATEGY) != Z_OK) {
        free(out);
        return NULL;
    }
    zs.next_in = (Bytef *)in;
    zs.avail_in = (uInt)in_len;
    zs.next_out = out;
    zs.avail_out = (uInt)bound;
    int rc = deflate(&zs, Z_FINISH);
    size_t produced = zs.total_out;
    deflateEnd(&zs);
    if (rc != Z_STREAM_END) {
        free(out);
        return NULL;
    }
    if (produced >= in_len) {
        free(out);
        *stored = 1;
        *out_len = in_len;
        unsigned char *copy = malloc(in_len ? in_len : 1);
        if (!copy) {
            abort();
        }
        memcpy(copy, in, in_len);
        return copy;
    }
    *out_len = produced;
    return out;
}

/* Serialize the whole part tree as a ZIP. Returns a malloc'd buffer. */
static unsigned char *xlsx_write_container(XlsxWorkbook *wb, size_t *out_len) {
    XlsxBuf body = {0};
    XlsxBuf dir = {0};
    size_t written = 0;

    for (size_t i = 0; i < wb->part_count; i++) {
        XlsxPart *p = &wb->parts[i];
        size_t comp_len = 0;
        int stored = 0;
        unsigned char *comp = xlsx_deflate(p->data, p->length, &comp_len, &stored);
        if (!comp) {
            free(body.data);
            free(dir.data);
            return NULL;
        }
        unsigned long crc = crc32(0L, Z_NULL, 0);
        crc = crc32(crc, (const Bytef *)p->data, (uInt)p->length);
        unsigned method = stored ? 0 : 8;
        size_t name_len = strlen(p->name);
        size_t local_off = written;

        /* Local file header. Timestamps are fixed rather than taken from the
         * clock: a workbook written twice from identical input must produce
         * identical bytes, or the round-trip test measures the clock. */
        xlsx_put32(&body, 0x04034b50);
        xlsx_put16(&body, 20);              /* version needed */
        xlsx_put16(&body, 0);               /* flags */
        xlsx_put16(&body, method);
        xlsx_put16(&body, 0);               /* mod time  (fixed) */
        xlsx_put16(&body, 0x21);            /* mod date  (fixed: 1980-01-01) */
        xlsx_put32(&body, crc);
        xlsx_put32(&body, (unsigned long)comp_len);
        xlsx_put32(&body, (unsigned long)p->length);
        xlsx_put16(&body, (unsigned)name_len);
        xlsx_put16(&body, 0);               /* extra len */
        xlsx_buf_put(&body, p->name, name_len);
        xlsx_buf_put(&body, comp, comp_len);
        written = body.len;

        /* Central directory entry. */
        xlsx_put32(&dir, 0x02014b50);
        xlsx_put16(&dir, 20);               /* version made by */
        xlsx_put16(&dir, 20);               /* version needed */
        xlsx_put16(&dir, 0);
        xlsx_put16(&dir, method);
        xlsx_put16(&dir, 0);
        xlsx_put16(&dir, 0x21);
        xlsx_put32(&dir, crc);
        xlsx_put32(&dir, (unsigned long)comp_len);
        xlsx_put32(&dir, (unsigned long)p->length);
        xlsx_put16(&dir, (unsigned)name_len);
        xlsx_put16(&dir, 0);                /* extra */
        xlsx_put16(&dir, 0);                /* comment */
        xlsx_put16(&dir, 0);                /* disk */
        xlsx_put16(&dir, 0);                /* internal attrs */
        xlsx_put32(&dir, 0);                /* external attrs */
        xlsx_put32(&dir, (unsigned long)local_off);
        xlsx_buf_put(&dir, p->name, name_len);

        free(comp);
    }

    size_t cd_off = body.len;
    xlsx_buf_put(&body, dir.data, dir.len);
    xlsx_put32(&body, 0x06054b50);
    xlsx_put16(&body, 0);
    xlsx_put16(&body, 0);
    xlsx_put16(&body, (unsigned)wb->part_count);
    xlsx_put16(&body, (unsigned)wb->part_count);
    xlsx_put32(&body, (unsigned long)dir.len);
    xlsx_put32(&body, (unsigned long)cd_off);
    xlsx_put16(&body, 0);                   /* comment length */

    free(dir.data);
    *out_len = body.len;
    return body.data;
}

static XlsxSheet *xlsx_find_sheet(XlsxWorkbook *wb, const char *name) {
    for (size_t i = 0; i < wb->sheet_count; i++) {
        if (strcmp(wb->sheets[i].name, name) == 0) {
            return &wb->sheets[i];
        }
    }
    return NULL;
}

/* NOTE: the guard opened at the top of the READER continues past here.
 * Everything below -- the formula evaluator, the recalc engine and the SQL
 * compiler -- reaches libxml2 and zlib types through the reader's structures,
 * so it cannot compile without them either. The `#endif` used to sit HERE, and
 * the module then grew several thousand lines past it: on a machine without
 * libxml2 headers the build FAILED at the first `xmlNodePtr` below rather than
 * degrading to a runtime error, which is the opposite of what this project's
 * optional-dependency rule promises. Found by building on riscv64, where
 * libxml2-dev was absent -- x86 dev boxes all had it, so nothing local could
 * have caught it. The matching #endif is now immediately before the
 * !HAVE_ZLIB || !HAVE_LIBXML2 stub block. */

/* ==================================================================== FORMULA
 *
 * Phase A+B of docs/xlsx_design.md §13.G: the expression evaluator (operators,
 * references, ranges) plus the durable-core functions.
 *
 * WHY THE EXPRESSION EVALUATOR IS THE FIRST MILESTONE. Measured on the Enron
 * corpus, four of the nine most-used "functions" are arithmetic operators
 * (+ - * /), so precedence, references and ranges carry the largest single
 * share of real usage before any function library exists.
 *
 * THE ORACLE, AND ITS LIMIT. An xlsx stores both the formula and Excel's own
 * cached result for every formula cell, so `xlsx.check` can evaluate each
 * formula and compare. Crucially this needs NO DEPENDENCY GRAPH: every input
 * cell already carries a cached value, so each formula can be checked in
 * isolation. The graph is only required once something is CHANGED.
 *
 * The limit is worth stating plainly: on a SYNTHETIC fixture the cached values
 * were written by hand, so `check` measures self-consistency, not conformance
 * to Excel. It becomes a real oracle only when pointed at a workbook Excel
 * actually wrote.
 *
 * VOLATILE FUNCTIONS CANNOT PARTICIPATE. NOW/TODAY/RAND are in the measured top
 * nine, and their cached value dates from whenever the workbook last
 * calculated, so comparing against it is meaningless. They are reported
 * separately rather than counted as agreements or failures. */

typedef enum { XV_NUM, XV_STR, XV_BOOL, XV_ERR, XV_EMPTY } XlsxValKind;

typedef struct {
    XlsxValKind kind;
    double num;
    char *str;              /* owned: STR text, or the ERR code */
} XlsxVal;

static XlsxVal xv_num(double d) { XlsxVal v = {XV_NUM, d, NULL}; return v; }
static XlsxVal xv_bool(int b) { XlsxVal v = {XV_BOOL, b ? 1 : 0, NULL}; return v; }
static XlsxVal xv_empty(void) { XlsxVal v = {XV_EMPTY, 0, NULL}; return v; }
static XlsxVal xv_str(const char *s) { XlsxVal v = {XV_STR, 0, copy_string(s)}; return v; }
static XlsxVal xv_err(const char *e) { XlsxVal v = {XV_ERR, 0, copy_string(e)}; return v; }
static void xv_free(XlsxVal v) { free(v.str); }

/* One cell of a parsed sheet snapshot. The snapshot exists so evaluation does
 * not re-parse the sheet XML per reference — checking a sheet of N formulas
 * would otherwise be O(N) full XML parses. */
typedef struct {
    long row, col;
    XlsxValKind kind;
    double num;
    char *str;
    char *formula;          /* NULL when the cell is a literal */
    int hidden;             /* the row's hidden="1" -- SUBTOTAL 101-111 needs it */
    /* <f t="array">: a CSE array formula. Evaluating one with scalar
     * semantics gives a plausible wrong number (implicit intersection turns
     * SUM(IF(NG=C4,D4)) into a per-row comparison), so these are REFUSED by
     * name until array semantics exist -- reported, never guessed. */
    int array_formula;
    long style;             /* the s attribute: its number format types the value (G13) */
} XlsxSnapCell;

/* A sheet snapshot, plus an INDEX from (row,col) to position.
 *
 * The index is not a micro-optimisation. Without it both lookups here are
 * linear scans of every cell, and they run inside per-formula loops, so the
 * cost is the PRODUCT: evaluating a sheet is O(formulas x refs x cells).
 * Measured on the Enron corpus, one real workbook
 * (john_griffith__15586__Crude.xlsx) has 182,752 cells and 50,343 formulas on
 * a single sheet -- billions of comparisons, and xlsx.check on it did not
 * finish inside 300 seconds. Reading the same file takes 0.44s, so the cost
 * was entirely in the scans, not the parsing.
 *
 * Open addressing, linear probing, power-of-two capacity at 2x count. Built
 * once when the snapshot is complete, and valid for its whole life because
 * recalculation mutates cell VALUES in place and never adds or removes a
 * cell. */
typedef struct {
    XlsxSnapCell *cells;
    size_t count;
    size_t *slots;      /* position + 1, or 0 for empty */
    size_t mask;        /* capacity - 1; capacity is a power of two */
    /* <mergeCells>, four numbers each: first row, first col, last row, last
     * col. What a merged heading spans (gap G19 from the gBASIC books). */
    long *merges;
    size_t nmerges;
} XlsxSnap;

static size_t xlsx_snap_hash(long row, long col) {
    /* 64-bit mix of the two coordinates; splitmix64's finaliser. */
    unsigned long long h = (unsigned long long)row * 0x9E3779B97F4A7C15ULL
                         ^ (unsigned long long)col * 0xC2B2AE3D27D4EB4FULL;
    h ^= h >> 30; h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 27; h *= 0x94D049BB133111EBULL;
    h ^= h >> 31;
    return (size_t)h;
}

static void xlsx_snap_build_index(XlsxSnap *s) {
    free(s->slots);
    s->slots = NULL;
    s->mask = 0;
    if (!s->count) return;
    size_t cap = 16;
    while (cap < s->count * 2) cap *= 2;
    s->slots = calloc(cap, sizeof(size_t));
    if (!s->slots) abort();
    s->mask = cap - 1;
    for (size_t i = 0; i < s->count; i++) {
        size_t p = xlsx_snap_hash(s->cells[i].row, s->cells[i].col) & s->mask;
        /* A duplicate ref keeps the FIRST occurrence, matching the previous
         * linear scan, which returned the first match. */
        while (s->slots[p]) {
            const XlsxSnapCell *e = &s->cells[s->slots[p] - 1];
            if (e->row == s->cells[i].row && e->col == s->cells[i].col) break;
            p = (p + 1) & s->mask;
        }
        if (!s->slots[p]) s->slots[p] = i + 1;
    }
}

/* Position of a cell, or (size_t)-1. */
static size_t xlsx_snap_pos(const XlsxSnap *s, long row, long col) {
    if (!s->slots) return (size_t)-1;
    size_t p = xlsx_snap_hash(row, col) & s->mask;
    while (s->slots[p]) {
        const XlsxSnapCell *e = &s->cells[s->slots[p] - 1];
        if (e->row == row && e->col == col) return s->slots[p] - 1;
        p = (p + 1) & s->mask;
    }
    return (size_t)-1;
}

static void xlsx_snap_free(XlsxSnap *s) {
    free(s->slots);
    s->slots = NULL;
    s->mask = 0;
    for (size_t i = 0; i < s->count; i++) {
        free(s->cells[i].str);
        free(s->cells[i].formula);
    }
    free(s->cells);
    s->cells = NULL;
    s->count = 0;
    free(s->merges);
    s->merges = NULL;
    s->nmerges = 0;
}

/* A SHEET WITH NO WORKSHEET PART.
 *
 * Excel writes VBA module and macro sheets into workbook.xml with an empty
 * relationship id -- <sheet name="Module1" state="veryHidden" r:id=""/> -- so
 * the sheet is genuinely part of the workbook while having no worksheet part
 * behind it. Treating that as "no such sheet" is simply false, and it breaks
 * the one loop every caller writes:
 *
 *     for each s in xlsx.sheets(wb) / for each c in xlsx.cells(wb, s)
 *
 * because xlsx.sheets lists the sheet that xlsx.cells then rejects.
 *
 * Measured, not guessed: scanning the 15,871-workbook Enron corpus, 400 files
 * (2.5%) carry such a sheet, and every single scan failure was this one case --
 * no ZIP, XML, or cell-parsing failure occurred in the whole corpus.
 *
 * So: reads treat a partless sheet as an EMPTY sheet, which is what it is; a
 * macro sheet has no cells. Writes still refuse, but say why. A name that is
 * genuinely not in the workbook still raises "no such sheet".
 */

/* ------------------------------------------------------------ SHARED FORMULAS
 *
 * Excel does not repeat a formula that was filled down a column. It writes the
 * text ONCE on the first cell --
 *
 *     <c r="C2"><f t="shared" ref="C2:C500" si="0">A2*B2</f><v>12</v></c>
 *
 * -- and every other cell in the run carries only a back-reference with NO
 * TEXT AT ALL:
 *
 *     <c r="C3"><f t="shared" si="0"/><v>15</v></c>
 *
 * Read naively, C3 has "a formula whose text is the empty string", which
 * evaluates to #VALUE!. That is not a cosmetic misreading: `xlsx.recalc`
 * WRITES evaluated values back, so it replaced every such cell with #VALUE! --
 * silent corruption of a real workbook, measured at 171 cells on the first
 * corpus file tried.
 *
 * This is not a rare shape. Across the Enron corpus, 61.0% of formula-bearing
 * workbooks use shared formulas, and 13.2 MILLION of the 20.7M formula cells
 * are continuations -- so nearly two thirds of every formula cell in the
 * corpus was being read as empty (docs/xlsx_design.md §13.J).
 *
 * Resolving one means TRANSLATING the master's text by the offset between the
 * two cells: relative references shift, absolute ones ($) do not. That is what
 * xlsx_translate_formula does, and getting it wrong is worse than not doing it
 * at all, because the result is a plausible number computed from the wrong
 * cells. */

/* Is s[i..] a cell reference token, and where does it end? Sets the parsed
 * column/row and which halves were absolute. Deliberately strict: the token
 * must be exactly [$]LETTERS[$]DIGITS, so `B2` is a reference while `B2B`,
 * `LOG10` and a bare defined name like `DateToday` are not. */
static int xlsx_ref_token(const char *s, size_t *len,
                          long *col, long *row, int *abs_col, int *abs_row) {
    size_t i = 0;
    *abs_col = 0; *abs_row = 0;
    if (s[i] == '$') { *abs_col = 1; i++; }
    size_t l0 = i;
    long c = 0;
    while (isalpha((unsigned char)s[i])) {
        c = c * 26 + (toupper((unsigned char)s[i]) - 'A' + 1);
        i++;
        if (i - l0 > 3) return 0;          /* no column beyond XFD */
    }
    if (i == l0) return 0;
    if (s[i] == '$') { *abs_row = 1; i++; }
    size_t d0 = i;
    long r = 0;
    while (isdigit((unsigned char)s[i])) {
        r = r * 10 + (s[i] - '0');
        i++;
        if (i - d0 > 7) return 0;
    }
    if (i == d0) return 0;
    /* A trailing letter, digit-continuation or '(' means this was part of a
     * longer name, not a reference. */
    if (isalnum((unsigned char)s[i]) || s[i] == '_' || s[i] == '(') return 0;
    *len = i; *col = c; *row = r;
    return 1;
}

/* Rewrite `src` as it would read if the formula were moved by (drow, dcol).
 * Returns a malloc'd string. Text inside string literals is copied verbatim,
 * and a reference shifted off the sheet becomes #REF!, as Excel does. */
static char *xlsx_translate_formula(const char *src, long drow, long dcol) {
    size_t cap = strlen(src) * 2 + 32, len = 0;
    char *out = malloc(cap);
    if (!out) abort();
    for (size_t i = 0; src[i];) {
        if (len + 32 > cap) {
            cap = cap * 2 + 32;
            char *g = realloc(out, cap);
            if (!g) abort();
            out = g;
        }
        /* A quoted string: copy through, honouring Excel's "" escape. A
         * reference-looking substring inside one is text, not a reference. */
        if (src[i] == '"') {
            out[len++] = src[i++];
            while (src[i]) {
                if (len + 4 > cap) {
                    cap = cap * 2 + 32;
                    char *g = realloc(out, cap);
                    if (!g) abort();
                    out = g;
                }
                if (src[i] == '"' && src[i + 1] == '"') {
                    out[len++] = src[i++]; out[len++] = src[i++];
                    continue;
                }
                if (src[i] == '"') { out[len++] = src[i++]; break; }
                out[len++] = src[i++];
            }
            continue;
        }
        /* A quoted sheet name ('My Sheet'!A1): copy the quoted part verbatim,
         * then let the reference after it translate normally. */
        if (src[i] == '\'') {
            out[len++] = src[i++];
            while (src[i]) {
                if (len + 4 > cap) {
                    cap = cap * 2 + 32;
                    char *g = realloc(out, cap);
                    if (!g) abort();
                    out = g;
                }
                if (src[i] == '\'' && src[i + 1] == '\'') {
                    out[len++] = src[i++]; out[len++] = src[i++];
                    continue;
                }
                if (src[i] == '\'') { out[len++] = src[i++]; break; }
                out[len++] = src[i++];
            }
            continue;
        }
        /* Only try a reference at a token BOUNDARY, so the "A1" tail of
         * `NAMEDA1` is never mistaken for one. */
        int boundary = (i == 0) || !(isalnum((unsigned char)src[i - 1]) ||
                                     src[i - 1] == '_' || src[i - 1] == '.' ||
                                     src[i - 1] == '$' || src[i - 1] == '!');
        size_t tl; long c, r; int ac, ar;
        if (boundary && (src[i] == '$' || isalpha((unsigned char)src[i])) &&
            xlsx_ref_token(src + i, &tl, &c, &r, &ac, &ar)) {
            long nc = ac ? c : c + dcol;
            long nr = ar ? r : r + drow;
            if (nc < 1 || nr < 1 || nc > 16384 || nr > 1048576) {
                memcpy(out + len, "#REF!", 5); len += 5;
            } else {
                char colname[8];
                size_t cl = 0;
                long t = nc;
                while (t > 0 && cl < sizeof colname - 1) {
                    long rem = (t - 1) % 26;
                    colname[cl++] = (char)('A' + rem);
                    t = (t - 1) / 26;
                }
                if (ac) out[len++] = '$';
                while (cl) out[len++] = colname[--cl];
                if (ar) out[len++] = '$';
                len += (size_t)snprintf(out + len, cap - len, "%ld", nr);
            }
            i += tl;
            continue;
        }
        out[len++] = src[i++];
    }
    out[len] = '\0';
    return out;
}

/* Parse one sheet into a snapshot. Sparse: only populated cells appear.
 * Returns 0 only when the sheet cannot be read at all; a sheet that exists but
 * has no worksheet part succeeds with an empty snapshot (see above). */
static int xlsx_snapshot(XlsxWorkbook *wb, const char *sheet_name, XlsxSnap *out) {
    out->cells = NULL;
    out->count = 0;
    out->slots = NULL;
    out->mask = 0;
    out->merges = NULL;     /* callers do not zero the struct: every field is set here */
    out->nmerges = 0;
    XlsxSheet *sheet = xlsx_find_sheet(wb, sheet_name);
    if (!sheet) {
        return 0;
    }
    if (!sheet->part) {
        return 1;   /* a macro/module sheet: real, and empty */
    }
    XlsxPart *sp = xlsx_find_part(wb, sheet->part);
    if (!sp) {
        return 0;
    }
    xmlDocPtr doc = xlsx_parse_part(sp);
    if (!doc) {
        return 0;
    }
    size_t cap = 0;
    /* Shared-formula bookkeeping: masters carry the text, continuations point
     * at one by si and are resolved after the sweep. */
    typedef struct { long si; const char *text; long row, col; } XlsxMaster;
    typedef struct { size_t cell; long si; } XlsxPending;
    XlsxMaster *mast = NULL; size_t mast_n = 0, mast_cap = 0;
    XlsxPending *pend = NULL; size_t pend_n = 0, pend_cap = 0;
    xmlNodePtr root = xmlDocGetRootElement(doc);
    for (xmlNodePtr n = root ? root->children : NULL; n; n = n->next) {
        if (xlsx_is(n, "mergeCells")) {
            for (xmlNodePtr m = n->children; m; m = m->next) {
                if (!xlsx_is(m, "mergeCell")) continue;
                char *ref = xlsx_prop(m, "ref");
                char *colon = ref ? strchr(ref, ':') : NULL;
                long c0, r0, c1, r1;
                if (colon) {
                    *colon = '\0';
                    if (xlsx_parse_ref(ref, &c0, &r0) && xlsx_parse_ref(colon + 1, &c1, &r1)) {
                        long *g = realloc(out->merges, (out->nmerges + 1) * 4 * sizeof *g);
                        if (!g) abort();
                        out->merges = g;
                        long *q = &out->merges[out->nmerges * 4];
                        q[0] = r0; q[1] = c0; q[2] = r1; q[3] = c1;
                        out->nmerges++;
                    }
                }
                free(ref);
            }
            continue;
        }
        if (!xlsx_is(n, "sheetData")) continue;
        for (xmlNodePtr r = n->children; r; r = r->next) {
            if (!xlsx_is(r, "row")) continue;
            /* Hidden is a ROW attribute, so it is read here and copied onto
             * each of the row's cells -- SUBTOTAL's 101-111 forms are defined
             * in terms of it, and by then the row element is long out of
             * scope. */
            char *hid = xlsx_prop(r, "hidden");
            int row_hidden = hid && (strcmp(hid, "1") == 0 || strcmp(hid, "true") == 0);
            free(hid);
            for (xmlNodePtr c = r->children; c; c = c->next) {
                if (!xlsx_is(c, "c")) continue;
                char *ref = xlsx_prop(c, "r");
                long col = 0, row = 0;
                if (!ref || !xlsx_parse_ref(ref, &col, &row)) { free(ref); continue; }
                free(ref);
                char *type = xlsx_prop(c, "t");
                char *sty = xlsx_prop(c, "s");
                long style_n = sty ? strtol(sty, NULL, 10) : 0;
                free(sty);
                char *formula = NULL, *vtext = NULL, *inl = NULL;
                long shared_si = -1;
                int shared_master = 0;
                int is_array = 0;
                for (xmlNodePtr k = c->children; k; k = k->next) {
                    if (xlsx_is(k, "f")) {
                        formula = xlsx_text_of(k);
                        char *ft = xlsx_prop(k, "t");
                        if (ft && strcmp(ft, "array") == 0) is_array = 1;
                        if (ft && strcmp(ft, "shared") == 0) {
                            char *si = xlsx_prop(k, "si");
                            if (si) shared_si = strtol(si, NULL, 10);
                            free(si);
                            /* The master is the one carrying the text; every
                             * other cell in the run has an empty <f/>. */
                            shared_master = formula && *formula;
                        }
                        free(ft);
                    }
                    else if (xlsx_is(k, "v")) vtext = xlsx_text_of(k);
                    else if (xlsx_is(k, "is")) inl = xlsx_text_of(k);
                }
                /* An empty <f/> is NOT a formula whose text is "" -- it is a
                 * continuation to be resolved once every master is known.
                 * Masters can in principle follow their continuations, so this
                 * cannot be done in one pass. */
                if (formula && !*formula) { free(formula); formula = NULL; }
                if (shared_si >= 0 && !shared_master) {
                    if (pend_n == pend_cap) {
                        pend_cap = pend_cap ? pend_cap * 2 : 64;
                        XlsxPending *g = realloc(pend, pend_cap * sizeof *g);
                        if (!g) abort();
                        pend = g;
                    }
                    pend[pend_n].cell = out->count;   /* filled in just below */
                    pend[pend_n].si = shared_si;
                    pend_n++;
                } else if (shared_master) {
                    if (mast_n == mast_cap) {
                        mast_cap = mast_cap ? mast_cap * 2 : 64;
                        XlsxMaster *g = realloc(mast, mast_cap * sizeof *g);
                        if (!g) abort();
                        mast = g;
                    }
                    mast[mast_n].si = shared_si;
                    mast[mast_n].text = formula;      /* borrowed, not owned */
                    mast[mast_n].row = row;
                    mast[mast_n].col = col;
                    mast_n++;
                }
                if (out->count == cap) {
                    cap = cap ? cap * 2 : 64;
                    XlsxSnapCell *g = realloc(out->cells, cap * sizeof(XlsxSnapCell));
                    if (!g) abort();
                    out->cells = g;
                }
                XlsxSnapCell *sc = &out->cells[out->count++];
                sc->row = row; sc->col = col; sc->formula = formula;
                sc->str = NULL; sc->num = 0; sc->kind = XV_EMPTY;
                sc->hidden = row_hidden;
                sc->array_formula = is_array;
                sc->style = style_n;
                if (type && strcmp(type, "s") == 0) {
                    long idx = xlsx_shared_index(vtext);
                    sc->kind = XV_STR;
                    sc->str = copy_string(idx >= 0 && (size_t)idx < wb->shared_count
                                          ? wb->shared[idx] : "");
                } else if (type && (strcmp(type, "inlineStr") == 0 || strcmp(type, "str") == 0)) {
                    sc->kind = XV_STR;
                    sc->str = copy_string(inl ? inl : (vtext ? vtext : ""));
                } else if (type && strcmp(type, "b") == 0) {
                    sc->kind = XV_BOOL;
                    sc->num = (vtext && strcmp(vtext, "0") != 0) ? 1 : 0;
                } else if (type && strcmp(type, "e") == 0) {
                    sc->kind = XV_ERR;
                    sc->str = copy_string(vtext ? vtext : "#ERROR");
                } else if (vtext) {
                    /* THE EVALUATOR NEEDS A VALUE, and the one thing it must
                     * not be given is a number nobody wrote: B5 is SUM(B2:B3),
                     * so a `1,250.5` read as 1 became a TOTAL. An unreadable
                     * stored value is an error cell here -- Excel's own answer
                     * for a value it cannot use -- so the error propagates and
                     * the sheet refuses to total rather than totalling the
                     * wrong thing. `cell()` answers `unknown` instead, because
                     * there the question is what the cell HOLDS, not what
                     * arithmetic over it gives. */
                    if (xlsx_num_shape(vtext)) {
                        sc->kind = XV_NUM;
                        sc->num = strtod(vtext, NULL);
                    } else {
                        sc->kind = XV_ERR;
                        sc->str = copy_string("#VALUE!");
                    }
                }
                free(type); free(vtext); free(inl);
            }
        }
    }
    /* Resolve shared-formula continuations now that every master is known.
     * Each gets the master's text translated by the offset between the two
     * cells, which is what makes A2*B2 on row 2 become A3*B3 on row 3. A
     * continuation whose master is missing (a damaged file) is left with no
     * formula rather than given a wrong one -- it keeps its cached value and
     * is simply not recalculated. */
    for (size_t i = 0; i < pend_n; i++) {
        const XlsxMaster *m = NULL;
        for (size_t k = 0; k < mast_n; k++) {
            if (mast[k].si == pend[i].si) { m = &mast[k]; break; }
        }
        if (!m || !m->text) continue;
        XlsxSnapCell *sc = &out->cells[pend[i].cell];
        sc->formula = xlsx_translate_formula(m->text, sc->row - m->row, sc->col - m->col);
    }
    free(mast);
    free(pend);
    xmlFreeDoc(doc);
    xlsx_snap_build_index(out);
    return 1;
}

static const XlsxSnapCell *xlsx_snap_at(const XlsxSnap *s, long row, long col) {
    size_t p = xlsx_snap_pos(s, row, col);
    return p == (size_t)-1 ? NULL : &s->cells[p];
}

/* ------------------------------------------------------------ formula lexer */

typedef enum {
    XT_END, XT_NUM, XT_STR, XT_REF, XT_NAME, XT_OP, XT_LPAREN, XT_RPAREN,
    XT_COMMA, XT_COLON, XT_ERRLIT
} XlsxTokKind;

typedef struct {
    XlsxTokKind kind;
    double num;
    char text[128];
    /* A reference may be QUALIFIED BY A SHEET: Data!A1, 'Nymex hist.'!A:B.
     * Measured on the corpus, cross-sheet references are the single largest
     * cause of disagreement -- 3.09M cells, 54% of all of them -- so the
     * qualifier travels with the token rather than being handled by callers.
     * Empty means "the sheet being evaluated".
     *
     * `external` marks the [n] form, '[4]CurveFetch'!$D$8, which names a
     * DIFFERENT WORKBOOK. That file is not in front of us, so it is reported
     * rather than guessed at -- 28% of the cross-sheet population. */
    char sheet[128];
    int external;
} XlsxTok;

typedef struct {
    const char *p;
    XlsxTok cur;
    int bad;
    /* DEFINED-NAME SPLICE. When `names_wb` is set, a bare name (XT_NAME not
     * followed by '(') that matches a defined name is replaced, AT THE LEXER,
     * by the tokens of its refersTo text: the current position is pushed onto
     * `resume` and `p` jumps into the definition (owned by the workbook, so
     * no lifetime juggling). End of the definition pops back. Splicing text
     * rather than evaluating a value is the point -- `Holidays` naming
     * $A$1:$A$3 must reach an argument collector as REF COLON REF so it
     * flattens as a range there.
     *
     * The stack cap is also the CYCLE GUARD: Loop1=Loop2, Loop2=Loop1 nests
     * a level per splice without ever popping, hits the cap, and the raw
     * name then flows through to die as #NAME? instead of hanging.
     *
     * NULL `names_wb` disables all of it, which keeps the SQL compiler and
     * the frame-backed xlsx.apply path byte-for-byte unchanged. */
    const XlsxWorkbook *names_wb;
    long names_sheet;             /* current sheet's workbook index; -1 unknown */
    const char *resume[16];
    int sp;
} XlsxLex;

/* Is the next non-space character an open paren? Distinguishes SUM(A1) -- and
 * SUM (A1), which Excel accepts -- from a bare name standing alone. */
static int xlsx_next_is_lparen(const XlsxLex *lx) {
    const char *q = lx->p;
    while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r') q++;
    return *q == '(';
}

/* The refersTo text for `name` on sheet `sheet_idx`, or NULL. Excel treats
 * defined names as case-insensitive; a sheet-local name shadows a global one
 * of the same spelling. */
static const char *xlsx_defined_lookup(const XlsxWorkbook *wb, long sheet_idx,
                                       const char *name) {
    if (!wb) return NULL;
    const char *global = NULL;
    for (size_t i = 0; i < wb->defined_count; i++) {
        if (strcasecmp(wb->defined[i].name, name) != 0) continue;
        if (wb->defined[i].local_sheet == sheet_idx && sheet_idx >= 0) {
            return wb->defined[i].refers;
        }
        if (wb->defined[i].local_sheet < 0 && !global) {
            global = wb->defined[i].refers;
        }
    }
    return global;
}

/* The workbook index of the sheet called `name`, for local-name scoping. */
static long xlsx_sheet_index(const XlsxWorkbook *wb, const char *name) {
    if (!wb || !name) return -1;
    for (size_t i = 0; i < wb->sheet_count; i++) {
        if (strcmp(wb->sheets[i].name, name) == 0) return (long)i;
    }
    return -1;
}

/* Scan the reference that follows a sheet qualifier's `!`. The sheet name is
 * already in lx->cur.sheet.
 *
 * This also accepts the WHOLE-COLUMN and WHOLE-ROW forms -- 'Nymex hist.'!A:B,
 * Data!$3:$7 -- which appear constantly in real lookup tables because the
 * author does not know how far the data will grow. A bare column letter is not
 * a cell reference, so it is emitted as a REF with row 0 meaning "unbounded",
 * and the range logic fills in the sheet's actual extent later. */
static void xlsx_lex_next(XlsxLex *lx);   /* sheet-qualified names splice, then re-lex */

static void xlsx_lex_sheet_qualified(XlsxLex *lx) {
    /* Excel rewrites a reference whose target was DELETED into a literal
     * #REF! in the FORMULA TEXT -- GRMSDetail!#REF! -- so an error literal
     * is a legal thing to find after the '!'. Refusing to tokenise it made
     * the whole formula #VALUE! where Excel caches #REF! (measured: the
     * joe_parks Position-report family, ~6,900 cells per book). The sheet
     * qualifier contributes nothing; the error is the value. */
    if (*lx->p == '#') {
        size_t en = 0;
        while (*lx->p && (isalnum((unsigned char)*lx->p) || strchr("#/!?_", *lx->p))) {
            if (en + 1 < sizeof lx->cur.text) lx->cur.text[en++] = *lx->p;
            lx->p++;
        }
        lx->cur.text[en] = '\0';
        lx->cur.kind = XT_ERRLIT;
        return;
    }
    size_t n = 0;
    while (*lx->p && (isalnum((unsigned char)*lx->p) || *lx->p == '$' || *lx->p == '_' ||
                      *lx->p == '.')) {
        if (*lx->p != '$' && n + 1 < sizeof lx->cur.text) lx->cur.text[n++] = *lx->p;
        lx->p++;
    }
    lx->cur.text[n] = '\0';
    long col, row;
    if (xlsx_parse_ref(lx->cur.text, &col, &row)) {
        lx->cur.kind = XT_REF;
        return;
    }
    /* Not a cell reference. Before assuming it is one end of a range, try a
     * SHEET-QUALIFIED DEFINED NAME -- EO9904.2!mthend, where the qualifier is
     * a SCOPE hint: the sheet's local name first, else the global one. This
     * was the largest slice of #REF!->num (30,938 cells / 137 books): the
     * name passed through as an unparseable REF and the cell read failed.
     * Bare column/row endpoints (Data!A:B, Data!$3:$7) must keep passing
     * through, so anything range-shaped (letters <= 3, or digits) is never
     * treated as a name. */
    if (*lx->cur.text && lx->names_wb && !lx->cur.external &&
        lx->sp < (int)(sizeof lx->resume / sizeof lx->resume[0])) {
        /* !external is a CORRECTNESS guard, not tidiness: [1]!Table names a
         * defined name in a DIFFERENT workbook, and resolving it against our
         * own names silently answered with the wrong workbook's value when a
         * name happened to collide -- proven red by the fixture's shadow
         * case before this line existed. */
        int letters = 1, digits = 1;
        for (const char *p = lx->cur.text; *p; p++) {
            if (!isalpha((unsigned char)*p)) letters = 0;
            if (!isdigit((unsigned char)*p)) digits = 0;
        }
        if (!((letters && strlen(lx->cur.text) <= 3) || digits)) {
            const char *rt = xlsx_defined_lookup(lx->names_wb,
                                 xlsx_sheet_index(lx->names_wb, lx->cur.sheet),
                                 lx->cur.text);
            if (rt) {
                lx->resume[lx->sp++] = lx->p;
                lx->p = rt;
                xlsx_lex_next(lx);
                return;
            }
        }
    }
    /* A bare column ("A") or row ("3"): only valid as one end of a range, and
     * xlsx_parse_ref rejects it. Pass it through as a REF and let the range
     * builder interpret it. */
    if (*lx->cur.text) {
        lx->cur.kind = XT_REF;
        return;
    }
    lx->bad = 1;
    lx->cur.kind = XT_END;
}

static void xlsx_lex_next(XlsxLex *lx) {
    while (*lx->p == ' ' || *lx->p == '\t' || *lx->p == '\n' || *lx->p == '\r') lx->p++;
    lx->cur.text[0] = '\0';
    lx->cur.sheet[0] = '\0';
    lx->cur.external = 0;
    char c = *lx->p;
    if (!c) {
        /* End of a SPLICED definition: pop back to just after the name. */
        if (lx->sp > 0) {
            lx->p = lx->resume[--lx->sp];
            xlsx_lex_next(lx);
            return;
        }
        lx->cur.kind = XT_END;
        return;
    }

    if (c == '(') { lx->p++; lx->cur.kind = XT_LPAREN; return; }
    if (c == ')') { lx->p++; lx->cur.kind = XT_RPAREN; return; }
    if (c == ',') { lx->p++; lx->cur.kind = XT_COMMA; return; }
    if (c == ':') { lx->p++; lx->cur.kind = XT_COLON; return; }

    if (c == '"') {
        /* "" is an escaped quote inside an Excel string literal. */
        lx->p++;
        size_t n = 0;
        while (*lx->p) {
            if (*lx->p == '"') {
                if (lx->p[1] == '"') { if (n + 1 < sizeof lx->cur.text) lx->cur.text[n++] = '"'; lx->p += 2; continue; }
                lx->p++; break;
            }
            if (n + 1 < sizeof lx->cur.text) lx->cur.text[n++] = *lx->p;
            lx->p++;
        }
        lx->cur.text[n] = '\0';
        lx->cur.kind = XT_STR;
        return;
    }

    /* A QUOTED SHEET NAME: 'Nymex hist.'!A:B. Quoting is required whenever the
     * name holds a space or punctuation, which is why 42% of the corpus's
     * cross-sheet references take this form -- more than the plain kind. '' is
     * an escaped apostrophe. */
    if (c == '\'') {
        lx->p++;
        size_t n = 0;
        while (*lx->p) {
            if (*lx->p == '\'') {
                if (lx->p[1] == '\'') {
                    if (n + 1 < sizeof lx->cur.sheet) lx->cur.sheet[n++] = '\'';
                    lx->p += 2;
                    continue;
                }
                lx->p++;
                break;
            }
            if (n + 1 < sizeof lx->cur.sheet) lx->cur.sheet[n++] = *lx->p;
            lx->p++;
        }
        lx->cur.sheet[n] = '\0';
        /* An external reference can be QUOTED, in which case the bracketed
         * workbook index sits INSIDE the quotes: '[1]FINANCIAL PIVOT'!B12. The
         * unquoted arm below keys on a leading '[' and never sees these, so
         * they were being taken for an ordinary sheet named "[1]FINANCIAL
         * PIVOT" -- which does not resolve, yielding #REF! WITHOUT marking the
         * cell unavailable, so xlsx.check scored it as a wrong ANSWER rather
         * than an absent input.
         *
         * Measured before the fix: 272,134 cells, 35% of every disagreement in
         * the corpus and the single largest cause. Quoting is forced by a space
         * in the name, so this is not a rare spelling -- §13.L already recorded
         * that the quoted form is 42% of the cross-sheet population. */
        if (lx->cur.sheet[0] == '[') lx->cur.external = 1;
        if (*lx->p != '!') { lx->bad = 1; lx->cur.kind = XT_END; return; }
        lx->p++;
        xlsx_lex_sheet_qualified(lx);
        return;
    }

    if (c == '#') {                       /* an error literal: #DIV/0! #N/A ... */
        size_t n = 0;
        while (*lx->p && (isalnum((unsigned char)*lx->p) || strchr("#/!?_", *lx->p))) {
            if (n + 1 < sizeof lx->cur.text) lx->cur.text[n++] = *lx->p;
            lx->p++;
        }
        lx->cur.text[n] = '\0';
        lx->cur.kind = XT_ERRLIT;
        return;
    }

    if (isdigit((unsigned char)c) || (c == '.' && isdigit((unsigned char)lx->p[1]))) {
        char *end = NULL;
        lx->cur.num = strtod(lx->p, &end);
        lx->p = end;
        lx->cur.kind = XT_NUM;
        return;
    }

    /* A reference or a name. `$` marks absolute addressing, which matters only
     * when a formula is COPIED; evaluating one in place, $A$1 and A1 name the
     * same cell, so the marker is stripped. */
    if (isalpha((unsigned char)c) || c == '_' || c == '$') {
        size_t n = 0;
        const char *start = lx->p;
        while (*lx->p && (isalnum((unsigned char)*lx->p) || *lx->p == '_' || *lx->p == '$' || *lx->p == '.')) {
            if (*lx->p != '$' && n + 1 < sizeof lx->cur.text) lx->cur.text[n++] = *lx->p;
            lx->p++;
        }
        lx->cur.text[n] = '\0';
        (void)start;
        /* An unquoted sheet qualifier: Data!A1. What was just scanned is the
         * SHEET NAME, not a reference. */
        if (*lx->p == '!') {
            snprintf(lx->cur.sheet, sizeof lx->cur.sheet, "%s", lx->cur.text);
            lx->p++;
            xlsx_lex_sheet_qualified(lx);
            return;
        }
        /* TRUE/FALSE are literals, not names. */
        long col, row;
        if (*lx->p == '(') {
            lx->cur.kind = XT_NAME;
        } else if (xlsx_parse_ref(lx->cur.text, &col, &row)) {
            lx->cur.kind = XT_REF;
        } else {
            lx->cur.kind = XT_NAME;
            /* A bare name in a workbook context: try the DEFINED NAMES. Not
             * when '(' follows (that is a function, even with a space), and
             * not past the stack cap (the cycle guard). TRUE/FALSE cannot be
             * defined names, so the failed lookup leaves them untouched. */
            if (lx->names_wb && !xlsx_next_is_lparen(lx) &&
                lx->sp < (int)(sizeof lx->resume / sizeof lx->resume[0])) {
                const char *rt = xlsx_defined_lookup(lx->names_wb, lx->names_sheet,
                                                     lx->cur.text);
                if (rt) {
                    lx->resume[lx->sp++] = lx->p;
                    lx->p = rt;
                    xlsx_lex_next(lx);
                    return;
                }
            }
        }
        return;
    }

    /* An EXTERNAL workbook reference begins with the bracketed index of an
     * entry in xl/externalLinks: [4]CurveFetch!$D$8. Consumed here so the
     * evaluator can report it as unavailable rather than the lexer failing on
     * a character it does not know. */
    if (c == '[') {
        size_t n = 0;
        lx->cur.sheet[n++] = '[';
        lx->p++;
        while (*lx->p && *lx->p != '!' ) {
            if (n + 1 < sizeof lx->cur.sheet) lx->cur.sheet[n++] = *lx->p;
            lx->p++;
        }
        lx->cur.sheet[n] = '\0';
        lx->cur.external = 1;
        if (*lx->p == '!') lx->p++;
        xlsx_lex_sheet_qualified(lx);
        return;
    }

    if (strchr("+-*/^&%=<>", c)) {
        size_t n = 0;
        lx->cur.text[n++] = c;
        lx->p++;
        if ((c == '<' && (*lx->p == '=' || *lx->p == '>')) || (c == '>' && *lx->p == '=')) {
            lx->cur.text[n++] = *lx->p;
            lx->p++;
        }
        lx->cur.text[n] = '\0';
        lx->cur.kind = XT_OP;
        return;
    }

    lx->bad = 1;
    lx->cur.kind = XT_END;
}

/* --------------------------------------------------- recursive-descent parse
 *
 * Evaluated directly rather than built into an AST first: Phase A only needs
 * one-shot evaluation, and the tree would be built and discarded per cell. When
 * the dependency graph arrives it will want a retained AST, and this becomes
 * the front half of it. */

/* Snapshots of OTHER sheets, taken on demand.
 *
 * A cross-sheet reference needs the referenced sheet parsed, and parsing it per
 * reference would be ruinous -- a sheet of N formulas each pointing at a lookup
 * table would re-parse that table N times. So each sheet is snapshotted at most
 * once per evaluation and kept until the evaluation ends.
 *
 * Values are read from the referenced sheet's CACHED values, exactly as a
 * same-sheet reference reads the snapshot rather than recomputing. That keeps
 * evaluation non-recursive across sheets, and it is why xlsx.recalc remains a
 * per-sheet operation -- see the note on xlsx_recalc. */
typedef struct {
    char *name;
    /* HEAP-ALLOCATED, not stored inline. The pool grows by realloc, and callers
     * hold the XlsxSnap* they were handed -- a range descriptor keeps one for
     * the length of a call. Storing snapshots inline meant the second sheet a
     * formula touched could move the first one out from under a live pointer,
     * which crashed on a real corpus workbook rather than merely reading
     * stale data. */
    XlsxSnap *snap;
    int ok;
} XlsxSheetCache;

/* Owned by the CALLER of a whole evaluation pass, not by one formula.
 * xlsx.check and xlsx.recalc walk thousands of formulas that all point at the
 * same lookup table; a per-formula cache would re-parse that sheet once per
 * formula, which is the same shape of blowup the (row,col) index removed. */
typedef struct {
    XlsxSheetCache *items;
    size_t count;
} XlsxSheetPool;

static void xlsx_pool_free(XlsxSheetPool *p) {
    for (size_t i = 0; i < p->count; i++) {
        free(p->items[i].name);
        if (p->items[i].snap) {
            if (p->items[i].ok) xlsx_snap_free(p->items[i].snap);
            free(p->items[i].snap);
        }
    }
    free(p->items);
    p->items = NULL; p->count = 0;
}

typedef struct {
    XlsxLex lx;
    XlsxWorkbook *wb;
    const XlsxSnap *snap;         /* the sheet being evaluated */
    const char *sheet_name;       /* its name, so Self!A1 resolves to itself */
    XlsxSheetPool *pool;          /* borrowed; lives for the whole pass */
    /* FRAME-BACKED evaluation (docs/xlsx_design.md §7's in-memory target).
     * When `fr` is set a reference resolves to a column of the frame at
     * `row_index` instead of to a cell of a sheet, so one formula can be run
     * down a whole column without a workbook in the picture at all. */
    const Value *fr;
    const Value *colmap;
    long row_index;
    /* The CELL BEING EVALUATED (1-based row; 0 = no cell context). Implicit
     * intersection is defined in terms of the formula's own position. */
    long cur_row;
    long cur_col;
    int depth;
    int unsupported;        /* set when a function is not implemented */
    char unsupported_name[64];
} XlsxEval;

/* What is refused, and by what name: the flag, and the name formatted into
 * its buffer. A name too long for it ENDS IN "..." so a cut one cannot pass
 * for a whole one (the blockers ranking counts refusals by name); it was cut
 * silently, which gcc 11 said at each site that formats one (2026-11-15). */
#if defined(__GNUC__)
static void xlsx_refuse_name(XlsxEval *ev, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#endif
static void xlsx_refuse_name(XlsxEval *ev, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(ev->unsupported_name, sizeof ev->unsupported_name, fmt, ap);
    va_end(ap);
    if (n >= (int)sizeof ev->unsupported_name) {
        memcpy(ev->unsupported_name + sizeof ev->unsupported_name - 4, "...", 4);
    }
    ev->unsupported = 1;
}

/* The snapshot for `sheet`, or NULL if there is no such sheet. An empty name
 * means the sheet under evaluation. */
static const XlsxSnap *xlsx_eval_sheet(XlsxEval *ev, const char *sheet) {
    if (!sheet || !*sheet) return ev->snap;
    if (ev->sheet_name && strcmp(sheet, ev->sheet_name) == 0) return ev->snap;
    if (!ev->pool) return NULL;
    for (size_t i = 0; i < ev->pool->count; i++) {
        if (strcmp(ev->pool->items[i].name, sheet) == 0) {
            return ev->pool->items[i].ok ? ev->pool->items[i].snap : NULL;
        }
    }
    XlsxSheetCache *g = realloc(ev->pool->items, (ev->pool->count + 1) * sizeof *g);
    if (!g) abort();
    ev->pool->items = g;
    XlsxSheetCache *slot = &ev->pool->items[ev->pool->count++];
    slot->name = copy_string(sheet);
    slot->snap = calloc(1, sizeof *slot->snap);
    if (!slot->snap) abort();
    slot->ok = xlsx_snapshot(ev->wb, sheet, slot->snap);
    return slot->ok ? slot->snap : NULL;
}

static XlsxVal xlsx_expr(XlsxEval *ev);

/* Defined with the SQL compiler further down; used here too. */
static const Value *xsql_lookup(const Value *rec, const char *key);

/* A gBASIC value as an evaluator value. */
static XlsxVal xlsx_from_gbasic(const Value *v) {
    if (!v) return xv_empty();
    switch (v->kind) {
    case VALUE_NUMBER:  return xv_num(v->as.num.value);
    case VALUE_BOOL:    return xv_bool(v->as.boolean);
    case VALUE_STRING:  return xv_str(v->as.string ? v->as.string : "");
    case VALUE_UNKNOWN: return xv_empty();
    default: {
        /* Money, dates and the rest arrive as their numeric or text form
         * rather than being refused: a frame built from a spreadsheet legitimately
         * holds them, and a formula over them should see what the cell held. */
        if (v->kind == VALUE_MONEY) {
            /* Money is a scaled integer; a spreadsheet cell is a double, so
             * this is the one place the conversion is deliberate and lossy. */
            double div = 1.0;
            int scale = (int)v->as.money.exponent + 4;   /* MONEY_GUARD_DIGITS */
            for (int i = 0; i < scale; i++) div *= 10.0;
            return xv_num((double)v->as.money.units / div);
        }
        return xv_empty();
    }
    }
}

/* Resolve a reference against the FRAME: column letter -> mapped column name
 * -> that column's value at the current row. */
static XlsxVal xlsx_frame_cell(XlsxEval *ev, const char *ref, long col) {
    /* A reference the mapping gives a literal for is a constant cell. */
    const Value *lit = xsql_lookup(ev->colmap, ref);
    if (lit) return xlsx_from_gbasic(lit);

    char letter[8];
    size_t li = 0;
    long c = col + 1;
    while (c > 0 && li < sizeof letter - 1) {
        letter[li++] = (char)('A' + (c - 1) % 26);
        c = (c - 1) / 26;
    }
    letter[li] = '\0';
    for (size_t i = 0; i < li / 2; i++) {
        char t = letter[i]; letter[i] = letter[li - 1 - i]; letter[li - 1 - i] = t;
    }
    const Value *name = xsql_lookup(ev->colmap, letter);
    if (!name || name->kind != VALUE_STRING) return xv_err("#REF!");
    const Value *colv = xsql_lookup(ev->fr, name->as.string);
    if (!colv || colv->kind != VALUE_ARRAY || !colv->as.array.store) return xv_err("#REF!");
    if (ev->row_index < 0 || (size_t)ev->row_index >= colv->as.array.store->count) {
        return xv_err("#REF!");
    }
    return xlsx_from_gbasic(&colv->as.array.store->items[ev->row_index]);
}

static XlsxVal xlsx_cell_value_in(XlsxEval *ev, const char *sheet, int external,
                                  const char *ref) {
    /* The external check comes BEFORE ref parsing: [1]!Table names a DEFINED
     * NAME in an external workbook, so `ref` is not ref-shaped at all, and
     * parsing first bounced it to a bare #REF! that never set the unsupported
     * flag -- which made the whole class count as wrong ANSWERS instead of
     * priced refusals. [1]Book1!A1 parsed, took this branch, and was reported
     * correctly, which is why the gap stayed invisible. */
    if (external && !ev->fr) {
        /* A different workbook, which is not open. Excel caches the last-known
         * value in xl/externalLinks, but reading a stale copy of a file we do
         * not have and presenting it as current would be exactly the confident
         * wrong number this module refuses. Reported by name instead. */
        xlsx_refuse_name(ev, "external workbook reference %s!%s", sheet, ref);
        return xv_err("#REF!");
    }
    long col, row;
    if (!xlsx_parse_ref(ref, &col, &row)) return xv_err("#REF!");
    if (ev->fr) {
        /* A frame has no sheets and no rows other than the one being
         * computed, so both are errors rather than something to guess at. */
        if (external || (sheet && *sheet)) return xv_err("#REF!");
        return xlsx_frame_cell(ev, ref, col);
    }
    const XlsxSnap *snap = xlsx_eval_sheet(ev, sheet);
    if (!snap) return xv_err("#REF!");
    const XlsxSnapCell *c = xlsx_snap_at(snap, row, col);
    if (!c) return xv_empty();
    switch (c->kind) {
    case XV_NUM:  return xv_num(c->num);
    case XV_BOOL: return xv_bool((int)c->num);
    case XV_STR:  return xv_str(c->str ? c->str : "");
    case XV_ERR:  return xv_err(c->str ? c->str : "#ERROR");
    default:      return xv_empty();
    }
}

/* Coerce for arithmetic. Empty is zero; a non-numeric string is #VALUE!,
 * matching Excel rather than silently reading as zero. */
static int xlsx_as_num(XlsxVal v, double *out) {
    switch (v.kind) {
    case XV_NUM:  *out = v.num; return 1;
    case XV_BOOL: *out = v.num; return 1;
    case XV_EMPTY: *out = 0; return 1;
    case XV_STR: {
        /* The empty STRING does not coerce: ""+1 is #VALUE! in Excel, and
         * coercing it to 0 turned the corpus's DATE(LEFT("",4),...) into
         * DATE(0,0,0) -> #NUM! where Excel cached #VALUE! -- 65k cells with
         * the right answer SHAPE and the wrong error name (§13.AB). It must
         * FAIL here explicitly: strtod("") also lands on *end == '\0', so
         * deleting the case would quietly keep the old behaviour. The empty
         * CELL (XV_EMPTY, above) still coerces to 0, which is Excel's rule. */
        if (!v.str || !*v.str) return 0;
        char *end = NULL;
        double d = strtod(v.str, &end);
        while (end && *end == ' ') end++;
        if (end && *end == '\0') { *out = d; return 1; }
        return 0;
    }
    default: return 0;
    }
}

static void xlsx_to_text(XlsxVal v, char *buf, size_t n) {
    switch (v.kind) {
    case XV_STR:  snprintf(buf, n, "%s", v.str ? v.str : ""); break;
    case XV_NUM:  snprintf(buf, n, "%.15g", v.num); break;
    case XV_BOOL: snprintf(buf, n, "%s", v.num ? "TRUE" : "FALSE"); break;
    case XV_ERR:  snprintf(buf, n, "%s", v.str ? v.str : "#ERROR"); break;
    default:      snprintf(buf, n, "%s", ""); break;
    }
}

/* ---- text helpers for the TEXT family -------------------------------------
 *
 * Excel measures string positions in CHARACTERS, not bytes, so LEFT/MID/FIND
 * and friends have to count UTF-8 codepoints. (Excel actually counts UTF-16
 * code units; those agree with codepoints for everything in the Basic
 * Multilingual Plane, differing only for astral characters like emoji, which
 * do not appear in the spreadsheets this module exists to read. Noted so the
 * difference is a known limit rather than a latent surprise.)
 *
 * Written here rather than reusing the interpreter's string helpers because
 * these operate on plain C strings from the XlsxVal model, which has no
 * StringHeader in front of it. */
static size_t xlsx_cp_len(const char *s) {
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if ((*p & 0xC0) != 0x80) n++;   /* count non-continuation bytes */
    }
    return n;
}

/* Byte offset of codepoint index `cp`, clamped to the end of the string, so a
 * caller asking past the end gets the terminator rather than walking off it. */
static size_t xlsx_cp_off(const char *s, size_t cp) {
    size_t seen = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        if ((*p & 0xC0) != 0x80) {
            if (seen == cp) break;
            seen++;
        }
        p++;
    }
    return (size_t)((const char *)p - s);
}

/* The full text of a value as an owned string. Distinct from xlsx_to_text,
 * which writes into a caller's fixed buffer: that is fine for a criteria
 * comparison but truncates a long cell, and LEFT/MID/SUBSTITUTE must not
 * silently operate on a truncated copy. Strings are taken directly; other
 * kinds are rendered through xlsx_to_text so the two agree on how a number or
 * boolean reads as text. */
static char *xlsx_text_dup(XlsxVal v) {
    if (v.kind == XV_STR) return copy_string(v.str ? v.str : "");
    char buf[256];
    xlsx_to_text(v, buf, sizeof buf);
    return copy_string(buf);
}

/* Case-insensitive substring search, for SEARCH. ASCII folding only, matching
 * the interpreter's own upper/lower. */
static const char *xlsx_stristr(const char *hay, const char *nee) {
    if (!*nee) return hay;
    for (const char *h = hay; *h; h++) {
        const char *a = h, *b = nee;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
        if (!*b) return h;
    }
    return NULL;
}

/* A range left UNMATERIALISED: where it is, not what is in it.
 *
 * VLOOKUP over a big lookup table is the dominant shape in real workbooks, and
 * expanding the table into a value list per call is ruinous -- one corpus
 * workbook calls VLOOKUP twice per formula over 'CP Trade Data'!$D$2:$P$6949,
 * a 90,324-cell rectangle, across thousands of formulas. Searching one column
 * of it costs 6,948 indexed lookups instead of 90,324 value copies.
 *
 * So the four functions that address a range BY POSITION take the descriptor
 * and read the cells they actually need. Everything else still gets the flat
 * list, because an aggregate genuinely does have to visit every cell. */
typedef struct {
    const XlsxSnap *snap;
    long r1, c1, r2, c2;
    int is_range;
} XlsxRangeDesc;

/* One cell of an unmaterialised range, addressed from its top-left. */
static XlsxVal xlsx_range_cell(const XlsxRangeDesc *d, long r, long c) {
    if (!d->is_range || !d->snap) return xv_empty();
    long row = d->r1 + r, col = d->c1 + c;
    if (row < d->r1 || row > d->r2 || col < d->c1 || col > d->c2) return xv_empty();
    const XlsxSnapCell *sc = xlsx_snap_at(d->snap, row, col);
    if (!sc) return xv_empty();
    switch (sc->kind) {
    case XV_NUM:  return xv_num(sc->num);
    case XV_BOOL: return xv_bool((int)sc->num);
    case XV_STR:  return xv_str(sc->str ? sc->str : "");
    case XV_ERR:  return xv_err(sc->str ? sc->str : "#ERROR");
    default:      return xv_empty();
    }
}

/* Could this token be one END of a range? A REF always can. A bare column
 * ("B") or row ("7") lexes as a NAME because it names no single cell, but it is
 * exactly what the whole-column form A:B is made of, so it qualifies too --
 * and only when it is purely letters or purely digits, which keeps a defined
 * name from being mistaken for one. */
static int xlsx_range_endpoint(const XlsxTok *t) {
    if (t->kind == XT_REF) return 1;
    if (t->kind != XT_NAME || !t->text[0]) return 0;
    int letters = 1, digits = 1;
    for (const char *p = t->text; *p; p++) {
        if (!isalpha((unsigned char)*p)) letters = 0;
        if (!isdigit((unsigned char)*p)) digits = 0;
    }
    return (letters && strlen(t->text) <= 3) || digits;
}

/* The extent of a sheet's populated cells. Used to give a WHOLE-COLUMN range a
 * finite size. */
static void xlsx_snap_extent(const XlsxSnap *s, long *max_row, long *max_col) {
    *max_row = 0; *max_col = 0;
    for (size_t i = 0; i < s->count; i++) {
        if (s->cells[i].row > *max_row) *max_row = s->cells[i].row;
        if (s->cells[i].col > *max_col) *max_col = s->cells[i].col;
    }
}

/* Resolve the two ends of a range, including the WHOLE-COLUMN and WHOLE-ROW
 * forms (A:B, 3:7) that a lookup table is usually written with because the
 * author does not know how far the data will grow.
 *
 * A:B nominally means 1,048,576 rows. Materialising that per formula is not an
 * option -- the corpus has sheets with tens of thousands of such formulas -- so
 * an open end is clamped to the sheet's ACTUAL extent, which contains every
 * value the range could have held anyway. */
static int xlsx_range_bounds(const XlsxSnap *snap, const char *a, const char *b,
                             long *c1, long *r1, long *c2, long *r2) {
    long mr = 0, mc = 0;
    int a_full_col = 1, b_full_col = 1, a_full_row = 1, b_full_row = 1;
    for (const char *p = a; *p; p++) { if (isdigit((unsigned char)*p)) a_full_col = 0; else a_full_row = 0; }
    for (const char *p = b; *p; p++) { if (isdigit((unsigned char)*p)) b_full_col = 0; else b_full_row = 0; }
    if (!*a || !*b) return 0;

    if (a_full_col && b_full_col) {          /* A:B -- whole columns */
        xlsx_snap_extent(snap, &mr, &mc);
        long ca = 0, cb = 0;
        for (const char *p = a; *p; p++) ca = ca * 26 + (toupper((unsigned char)*p) - 'A' + 1);
        for (const char *p = b; *p; p++) cb = cb * 26 + (toupper((unsigned char)*p) - 'A' + 1);
        /* xlsx_parse_ref stores columns ZERO-based (A -> 0) while rows stay
         * 1-based, so the letter value must be decremented to match. Getting
         * this wrong reads the neighbouring column, which is invisible when the
         * neighbour happens to hold a plausible value: COUNTA(A:A) returned the
         * right answer for the wrong column purely because column B also had
         * four entries. */
        *c1 = ca - 1; *c2 = cb - 1; *r1 = 1; *r2 = mr ? mr : 1;
        return 1;
    }
    if (a_full_row && b_full_row) {          /* $3:$7 -- whole rows */
        xlsx_snap_extent(snap, &mr, &mc);
        *r1 = strtol(a, NULL, 10); *r2 = strtol(b, NULL, 10);
        /* Columns are ZERO-based (the comment above about A -> 0), so the
         * whole-row span starts at 0. Starting at 1 skipped column A -- found
         * red by SUM($7:$7) over a row whose first cell sits in A. */
        *c1 = 0; *c2 = mc ? mc : 1;
        return 1;
    }
    return xlsx_parse_ref(a, c1, r1) && xlsx_parse_ref(b, c2, r2);
}

/* IMPLICIT INTERSECTION: a RANGE arriving where a single value is needed.
 * IF(REF_DT<=LastDay,...) with REF_DT naming a whole column is not an array
 * formula -- Excel's pre-dynamic-array rule takes the element of the range on
 * the formula's OWN ROW (single-column range) or own column (single-row
 * range). Surfaced by the defined-names splice: these cells used to die
 * anonymously as unknown functions, and the moment names resolved, whole
 * workbook families answered the comparison against the range's first
 * endpoint instead -- a plausible boolean where Excel cached a number.
 *
 * A rectangle spanning both dimensions, and a formula sitting outside the
 * range's band, are #VALUE! -- which is Excel's answer, not a refusal. */
static XlsxVal xlsx_intersect_range(XlsxEval *ev, const char *sheet, int ext,
                                    const char *first, const char *second) {
    if (ev->fr) return xv_err("#REF!");
    if (ext) {
        xlsx_refuse_name(ev, "external workbook reference %s", sheet);
        return xv_err("#REF!");
    }
    const XlsxSnap *rs = xlsx_eval_sheet(ev, sheet);
    long c1, r1, c2, r2;
    if (!rs || !xlsx_range_bounds(rs, first, second, &c1, &r1, &c2, &r2)) {
        return xv_err("#REF!");
    }
    if (c1 > c2) { long t = c1; c1 = c2; c2 = t; }
    if (r1 > r2) { long t = r1; r1 = r2; r2 = t; }
    /* cur_row is 0 only when no cell is being evaluated (rows are 1-based). */
    if (ev->cur_row <= 0) return xv_err("#VALUE!");
    long row, col;
    if (c1 == c2) {
        col = c1;
        row = (r1 == r2) ? r1 : ev->cur_row;
    } else if (r1 == r2) {
        row = r1;
        col = ev->cur_col;
    } else {
        return xv_err("#VALUE!");
    }
    if (row < r1 || row > r2 || col < c1 || col > c2) return xv_err("#VALUE!");
    const XlsxSnapCell *sc = xlsx_snap_at(rs, row, col);
    if (!sc) return xv_empty();
    switch (sc->kind) {
    case XV_NUM:  return xv_num(sc->num);
    case XV_BOOL: return xv_bool((int)sc->num);
    case XV_STR:  return xv_str(sc->str ? sc->str : "");
    case XV_ERR:  return xv_err(sc->str ? sc->str : "#ERROR");
    default:      return xv_empty();
    }
}

/* Collect a function argument. A bare range (B2:B3) expands to its cells; every
 * other argument yields one value.
 *
 * `srcs`, when non-NULL, receives the SOURCE CELL behind each value, or NULL
 * for anything computed rather than read. Only SUBTOTAL needs it, and it needs
 * it for two things it cannot do from the values alone: skip hidden rows, and
 * skip cells that are themselves SUBTOTALs. Both are properties of where a
 * value came from, which flattening to a value list would otherwise discard. */
static void xlsx_arg_values(XlsxEval *ev, XlsxVal **vals, const XlsxSnapCell ***srcs,
                            size_t *n, size_t *cap, long *out_rows, long *out_cols,
                            XlsxRangeDesc *out_range, int lazy) {
    /* A range is ENDPOINT COLON ENDPOINT and can only appear as a whole
     * argument. */
    if (xlsx_range_endpoint(&ev->lx.cur)) {
        char first[128], sheet[128];
        int ext = ev->lx.cur.external;
        snprintf(first, sizeof first, "%s", ev->lx.cur.text);
        snprintf(sheet, sizeof sheet, "%s", ev->lx.cur.sheet);
        XlsxLex save = ev->lx;
        xlsx_lex_next(&ev->lx);
        if (ev->lx.cur.kind == XT_COLON) {
            xlsx_lex_next(&ev->lx);
            if (xlsx_range_endpoint(&ev->lx.cur)) {
                char second[128];
                snprintf(second, sizeof second, "%s", ev->lx.cur.text);
                /* Look one token PAST the range before committing to it.
                 * IF(REF_DT<=LastDay,...) is a range followed by an operator
                 * -- not a whole-argument range but a scalar expression over
                 * one -- so it rewinds and the expression parser applies
                 * implicit intersection instead. */
                xlsx_lex_next(&ev->lx);
                if (ev->lx.cur.kind != XT_OP) {
                long c1, r1, c2, r2;
                /* FRAME MODE: a range is a row range over the mapped columns,
                 * and there is no snapshot to consult. A row-SPANNING range
                 * has no meaning here -- a frame row cannot see its
                 * neighbours -- so it yields #REF! rather than a partial sum,
                 * which is what silently returning only the first column would
                 * have been. */
                if (ev->fr) {
                    if (xlsx_parse_ref(first, &c1, &r1) &&
                        xlsx_parse_ref(second, &c2, &r2)) {
                        if (c1 > c2) { long t = c1; c1 = c2; c2 = t; }
                        for (long c = c1; c <= c2; c++) {
                            XlsxVal v = (r1 == r2) ? xlsx_frame_cell(ev, "", c)
                                                   : xv_err("#REF!");
                            if (*n == *cap) {
                                *cap = *cap ? *cap * 2 : 8;
                                XlsxVal *g = realloc(*vals, *cap * sizeof(XlsxVal));
                                if (!g) abort();
                                *vals = g;
                                if (srcs) {
                                    const XlsxSnapCell **gs = realloc(*srcs, *cap * sizeof(*gs));
                                    if (!gs) abort();
                                    *srcs = gs;
                                }
                            }
                            if (srcs) (*srcs)[*n] = NULL;
                            (*vals)[(*n)++] = v;
                        }
                        if (out_rows) *out_rows = 1;
                        if (out_cols) *out_cols = c2 - c1 + 1;
                        return;
                    }
                }
                const XlsxSnap *rs = ext ? NULL : xlsx_eval_sheet(ev, sheet);
                if (ext) {
                    xlsx_refuse_name(ev, "external workbook reference %s", sheet);
                }
                if (rs && xlsx_range_bounds(rs, first, second, &c1, &r1, &c2, &r2)) {
                    if (c1 > c2) { long t = c1; c1 = c2; c2 = t; }
                    if (r1 > r2) { long t = r1; r1 = r2; r2 = t; }
                    if (out_range) {
                        out_range->snap = rs; out_range->is_range = 1;
                        out_range->r1 = r1; out_range->c1 = c1;
                        out_range->r2 = r2; out_range->c2 = c2;
                    }
                    if (out_rows) *out_rows = r2 - r1 + 1;
                    if (out_cols) *out_cols = c2 - c1 + 1;
                    if (lazy) {           /* the caller will read cells itself */
                        return;
                    }
                    for (long r = r1; r <= r2; r++) {
                        for (long c = c1; c <= c2; c++) {
                            const XlsxSnapCell *sc = xlsx_snap_at(rs, r, c);
                            XlsxVal v = xv_empty();
                            if (sc) {
                                switch (sc->kind) {
                                case XV_NUM: v = xv_num(sc->num); break;
                                case XV_BOOL: v = xv_bool((int)sc->num); break;
                                case XV_STR: v = xv_str(sc->str ? sc->str : ""); break;
                                case XV_ERR: v = xv_err(sc->str ? sc->str : "#ERROR"); break;
                                default: break;
                                }
                            }
                            if (*n == *cap) {
                                *cap = *cap ? *cap * 2 : 8;
                                XlsxVal *g = realloc(*vals, *cap * sizeof(XlsxVal));
                                if (!g) abort();
                                *vals = g;
                                if (srcs) {
                                    const XlsxSnapCell **gs =
                                        realloc(*srcs, *cap * sizeof(*gs));
                                    if (!gs) abort();
                                    *srcs = gs;
                                }
                            }
                            if (srcs) (*srcs)[*n] = sc;
                            (*vals)[(*n)++] = v;
                        }
                    }
                    if (out_rows) *out_rows = r2 - r1 + 1;
                    if (out_cols) *out_cols = c2 - c1 + 1;
                    return;
                }
                }
            }
        }
        ev->lx = save;   /* not a range after all; re-parse as an expression */
    }
    /* A single REF is still a cell read, so it keeps its provenance: a grand
     * total written SUBTOTAL(9,B2,B5,B9) over individual subtotal cells must
     * exclude them exactly as the range form does. */
    const XlsxSnapCell *one = NULL;
    if (srcs && ev->lx.cur.kind == XT_REF && !ev->lx.cur.external) {
        long c0, r0;
        const XlsxSnap *os = xlsx_eval_sheet(ev, ev->lx.cur.sheet);
        if (os && xlsx_parse_ref(ev->lx.cur.text, &c0, &r0)) one = xlsx_snap_at(os, r0, c0);
    }
    XlsxVal v = xlsx_expr(ev);
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 8;
        XlsxVal *g = realloc(*vals, *cap * sizeof(XlsxVal));
        if (!g) abort();
        *vals = g;
        if (srcs) {
            const XlsxSnapCell **gs = realloc(*srcs, *cap * sizeof(*gs));
            if (!gs) abort();
            *srcs = gs;
        }
    }
    if (srcs) (*srcs)[*n] = one;
    (*vals)[(*n)++] = v;
    if (out_rows) *out_rows = 1;
    if (out_cols) *out_cols = 1;
}

static int xlsx_is_volatile(const char *name) {
    return strcmp(name, "NOW") == 0 || strcmp(name, "TODAY") == 0 ||
           strcmp(name, "RAND") == 0 || strcmp(name, "RANDBETWEEN") == 0;
}

/* ------------------------------------------------------- Excel date serials
 *
 * A date in Excel is a NUMBER: days since the epoch, with the time of day as
 * the fraction. Only the cell's number format distinguishes 45000 from a date,
 * which is why the reader preserves style indices (§13.B).
 *
 * THE EPOCH IS 1899-12-30, NOT 1900-01-01. Lotus 1-2-3 treated 1900 as a leap
 * year; Excel reproduced the bug deliberately for file compatibility and is
 * stuck with it. So serial 60 is the day that never existed, 1900-02-29, and
 * every serial from 61 on is one greater than a correct day count would give.
 * Shifting the epoch back two days makes all dates from 1900-03-01 onward come
 * out right, which is the whole range anyone has data in. Dates before that are
 * REFUSED rather than returned off by one -- see xlsx_serial_from_civil.
 *
 * 25569 is the resulting serial for 1970-01-01, the well-known constant. */
#define XLSX_EPOCH_1970 25569
#define XLSX_SERIAL_1900_03_01 61

/* Days since 1970-01-01 for a proleptic Gregorian date (Howard Hinnant's
 * days_from_civil). Exact for the whole range we care about, and it does not
 * call mktime, whose DST normalisation would shift a bare date by an hour. */
static long xlsx_days_from_civil(long y, unsigned m, unsigned d) {
    y -= m <= 2;
    const long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153u * (m + (m > 2 ? -3 : 9)) + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097L + (long)doe - 719468L;
}

/* The Excel serial for a civil date, or -1 if it predates the epoch bug's
 * safe range. Refusing is deliberate: 1900-01-01..1900-02-28 would each need a
 * different correction, and returning a silently-wrong day is the failure mode
 * this module exists to avoid. */
static double xlsx_serial_from_civil(long y, unsigned m, unsigned d) {
    double s = (double)xlsx_days_from_civil(y, m, d) + XLSX_EPOCH_1970;
    if (s < XLSX_SERIAL_1900_03_01) return -1;
    return s;
}

/* A date ARGUMENT: already a serial, or text Excel would coerce to one.
 * Kept separate from xlsx_as_num rather than folded into it, so that widening
 * what counts as a number cannot quietly change the meaning of ordinary
 * arithmetic elsewhere in the evaluator. */
static int xlsx_as_serial(XlsxVal v, double *out);

static long xlsx_days_in_month(long y, unsigned m) {
    static const int len[13] = {0,31,28,31,30,31,30,31,31,30,31,30,31};
    if (m < 1 || m > 12) return 30;
    if (m == 2) {
        int leap = (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
        return leap ? 29 : 28;
    }
    return len[m];
}

/* The inverse of xlsx_serial_from_civil (Hinnant's civil_from_days). Returns 0
 * for a serial inside the range the 1900 leap-year bug makes ambiguous, so a
 * date function refuses rather than answering one day out. */
static int xlsx_civil_from_serial(double serial, long *y, long *m, long *d) {
    if (serial < 0) return 0;
    /* Serials 0..60 predate the 1900 leap-year bug's correction point, so the
     * proleptic Gregorian arithmetic below is off by one there. Excel's mapping
     * in that range is nevertheless WELL DEFINED -- it is wrong about history,
     * not ambiguous -- and since this module implements Excel, matching it
     * exactly is the correct answer rather than a concession:
     *
     *     0        1900-01-00   (Excel's day zero; DAY(0) really is 0)
     *     1..31    1900-01-01 .. 1900-01-31
     *     32..59   1900-02-01 .. 1900-02-28
     *     60       1900-02-29   the phantom day Lotus invented and Excel kept
     *
     * This range used to be refused wholesale, on the reasoning that answering
     * one day out is worse than not answering. That was right about the risk
     * and wrong about the cost: an EMPTY cell coerces to serial 0, so every
     * YEAR/MONTH/DAY of a blank date cell failed -- and the shape
     * `(YEAR(Q)-YEAR(P))*12+MONTH(Q)-MONTH(P)+1` over blank rows is ubiquitous
     * in real workbooks, where Excel answers 1 and we answered #VALUE!.
     * Measured as the dominant cause of the `#VALUE!`-vs-number disagreement
     * class, itself 25% of all remaining disagreements. */
    if (serial < XLSX_SERIAL_1900_03_01) {
        long ser = (long)serial;
        *y = 1900;
        if (ser == 0)       { *m = 1; *d = 0; }
        else if (ser <= 31) { *m = 1; *d = ser; }
        else if (ser <= 59) { *m = 2; *d = ser - 31; }
        else                { *m = 2; *d = 29; }
        return 1;
    }
    long z = (long)serial - XLSX_EPOCH_1970 + 719468L;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned long doe = (unsigned long)(z - era * 146097L);
    unsigned long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long yy = (long)yoe + era * 400;
    unsigned long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned long mp = (5 * doy + 2) / 153;
    unsigned long dd = doy - (153 * mp + 2) / 5 + 1;
    unsigned long mm = mp + (mp < 10 ? 3 : -9);
    *y = yy + (mm <= 2);
    *m = (long)mm;
    *d = (long)dd;
    return 1;
}

/* An English month name or its 3-letter abbreviation, case-insensitive.
 * ENGLISH ONLY, deliberately: what Excel accepts here is locale-dependent,
 * the measured corpus is US English, and guessing at other locales' names
 * would trade a visible refusal for a silent wrong month. */
static int xlsx_month_name(const char *s, long *m) {
    static const char *names[12] = {
        "JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE",
        "JULY", "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"
    };
    size_t len = strlen(s);
    if (len < 3) return 0;
    for (int i = 0; i < 12; i++) {
        int abbrev = len == 3 && strncasecmp(s, names[i], 3) == 0;
        int full = strcasecmp(s, names[i]) == 0;
        if (abbrev || full) { *m = i + 1; return 1; }
    }
    return 0;
}

static int xlsx_as_serial(XlsxVal v, double *out) {
    if (v.kind == XV_NUM || v.kind == XV_BOOL || v.kind == XV_EMPTY) {
        return xlsx_as_num(v, out);
    }
    if (v.kind != XV_STR || !v.str) return 0;
    long y = 0, m = 0, d = 0;
    if (sscanf(v.str, "%ld-%ld-%ld", &y, &m, &d) == 3 ||
        sscanf(v.str, "%ld/%ld/%ld", &m, &d, &y) == 3) {
        if (m < 1 || m > 12 || d < 1 || d > xlsx_days_in_month(y, (unsigned)m)) return 0;
        double s = xlsx_serial_from_civil(y, (unsigned)m, (unsigned)d);
        if (s < 0) return 0;
        *out = s;
        return 1;
    }
    /* The MONTH-NAME form -- "01-JAN-2001", "5-Dec-2001", "15-mar-99" --
     * which the corpus's date functions receive as TEXT constantly (MONTH(E5)
     * over a text column of DD-MMM-YYYY: 7,484 cells in one book). A
     * two-digit year pivots the way Excel's does: 00-29 is 2000s, 30-99 is
     * 1900s. */
    char mon[16];
    if (sscanf(v.str, "%ld-%15[A-Za-z]-%ld", &d, mon, &y) == 3 &&
        xlsx_month_name(mon, &m)) {
        if (y >= 0 && y < 100) y += (y < 30) ? 2000 : 1900;
        if (d < 1 || d > xlsx_days_in_month(y, (unsigned)m)) return 0;
        double s = xlsx_serial_from_civil(y, (unsigned)m, (unsigned)d);
        if (s < 0) return 0;
        *out = s;
        return 1;
    }
    return xlsx_as_num(v, out);
}

/* The current instant as an Excel serial, in LOCAL time -- Excel's NOW() is
 * local, and a UTC answer would be a day out for half the world near midnight.
 *
 * GBASIC_XLSX_NOW is a TEST SEAM, and the only reason it exists: the epoch
 * above is exactly the kind of arithmetic that is wrong by one and stays wrong,
 * and a test that can only assert "NOW is a plausible number" would never catch
 * that. Set it to an integer number of seconds since the Unix epoch (UTC) to
 * pin the clock. Unset -- always, outside the test suite -- the real clock is
 * used. It is read fresh on each call rather than cached, so a test can step
 * it between recalculations. */
static double xlsx_now_serial(void) {
    time_t t;
    const char *pin = getenv("GBASIC_XLSX_NOW");
    if (pin && *pin) {
        char *end = NULL;
        long long v = strtoll(pin, &end, 10);
        if (end && *end == '\0') {
            t = (time_t)v;
        } else {
            t = time(NULL);
        }
    } else {
        t = time(NULL);
    }
    struct tm lt;
    if (!gb_localtime(&t, &lt)) return 0;
    double day = xlsx_serial_from_civil((long)lt.tm_year + 1900,
                                        (unsigned)lt.tm_mon + 1,
                                        (unsigned)lt.tm_mday);
    if (day < 0) return 0;
    double frac = ((double)lt.tm_hour * 3600.0 + (double)lt.tm_min * 60.0 +
                   (double)lt.tm_sec) / 86400.0;
    return day + frac;
}

/* ------------------------------------------------- post-2001 function naming
 *
 * A function newer than the original ECMA-376 function list is not stored under
 * its own name. Excel writes it with a FUTURE-FUNCTION PREFIX so that an older
 * reader cannot mistake it for something it knows:
 *
 *     XLOOKUP(...)      is stored as  _xlfn.XLOOKUP(...)
 *     SORT(...)         is stored as  _xlfn._xlws.SORT(...)     worksheet-only
 *     LET(x, A1, x*2)   is stored as  _xlfn.LET(_xlpm.x, A1, _xlpm.x*2)
 *
 * The split is by SCHEMA VERSION, not by release year, which is why the
 * 2007-era additions -- IFERROR, SUMIFS, COUNTIFS, AVERAGEIFS, EOMONTH,
 * YEARFRAC, NETWORKDAYS -- carry no prefix at all while STDEV.S and IFNA do.
 * Verified by generating each one and reading the bytes back, not assumed.
 *
 * Stripping these is a precondition for supporting ANY modern function: without
 * it every one of them is an unknown name however well it is implemented.
 *
 * What must NOT be stripped: `_xll.` (a third-party add-in, e.g. Enron's
 * _xll.HPVAL, 9,240 uses in the corpus) and `_xludf.` (a VBA user-defined
 * function). Those genuinely cannot be evaluated, and reporting them by their
 * real name is the point -- they are the 3.0% ceiling in §13.I. */
static const char *xlsx_strip_future_prefix(const char *name) {
    for (;;) {
        if (strncasecmp(name, "_xlfn.", 6) == 0) { name += 6; continue; }
        if (strncasecmp(name, "_xlws.", 6) == 0) { name += 6; continue; }
        break;
    }
    return name;
}

/* ------------------------------------------------------ criteria matching
 *
 * Shared by the whole IF-criteria family (SUMIF, SUMIFS, and kin). A criterion is a VALUE with an optional
 * leading comparison operator, all inside one string: ">4", "<>x", "apple",
 * "<=2026-01-01". A bare value means equality.
 *
 * Two rules that are easy to get wrong and silently produce plausible totals:
 *   * a NUMERIC criterion compares numerically, so ">4" matches 12 -- string
 *     comparison would put "12" before "4" and quietly drop it;
 *   * text comparison is CASE-INSENSITIVE in Excel, so "apple" matches "Apple".
 *
 * Wildcards (* and ?) are supported for text equality, since a criterion like
 * "Loan*" is ordinary in exactly the report-shaped work this is for. */
static int xlsx_wild_match(const char *pat, const char *s) {
    /* Iterative backtracking: no recursion, so a pathological pattern cannot
     * blow the stack the way the JSON parser once did. */
    const char *star = NULL, *ss = s;
    while (*s) {
        if (*pat == '~' && (pat[1] == '*' || pat[1] == '?')) {
            /* ~ escapes a literal * or ? in Excel criteria. */
            if (tolower((unsigned char)pat[1]) != tolower((unsigned char)*s)) {
                if (!star) return 0;
                pat = star + 1; s = ++ss; continue;
            }
            pat += 2; s++; continue;
        }
        if (*pat == '?' || tolower((unsigned char)*pat) == tolower((unsigned char)*s)) {
            pat++; s++; continue;
        }
        if (*pat == '*') { star = pat++; ss = s; continue; }
        if (star) { pat = star + 1; s = ++ss; continue; }
        return 0;
    }
    while (*pat == '*') pat++;
    return *pat == '\0';
}

static int xlsx_criteria_match(XlsxVal v, const char *crit) {
    if (!crit) return 0;
    /* Split off a leading comparison operator. */
    int op = '='; size_t skip = 0;
    if (crit[0] == '>' && crit[1] == '=') { op = 'G'; skip = 2; }
    else if (crit[0] == '<' && crit[1] == '=') { op = 'L'; skip = 2; }
    else if (crit[0] == '<' && crit[1] == '>') { op = 'N'; skip = 2; }
    else if (crit[0] == '>') { op = '>'; skip = 1; }
    else if (crit[0] == '<') { op = '<'; skip = 1; }
    else if (crit[0] == '=') { op = '='; skip = 1; }
    const char *rhs = crit + skip;

    /* Numeric comparison when the criterion's value is a number AND the cell
     * holds one. An empty cell participates in no comparison but equality
     * against an empty criterion. */
    char *end = NULL;
    double rnum = strtod(rhs, &end);
    int rhs_numeric = end && end != rhs && *end == '\0';

    if (rhs_numeric && (v.kind == XV_NUM || v.kind == XV_BOOL)) {
        double x = v.num;
        switch (op) {
        case '>': return x > rnum;
        case '<': return x < rnum;
        case 'G': return x >= rnum;
        case 'L': return x <= rnum;
        case 'N': return x != rnum;
        default:  return x == rnum;
        }
    }

    /* Otherwise compare as text, case-insensitively. */
    char buf[256];
    xlsx_to_text(v, buf, sizeof buf);
    if (v.kind == XV_EMPTY) buf[0] = '\0';
    if (op == '=' || op == 'N') {
        int eq;
        if (strpbrk(rhs, "*?")) eq = xlsx_wild_match(rhs, buf);
        else eq = strcasecmp(buf, rhs) == 0;
        /* An empty cell does not satisfy "not equal to X" in Excel. */
        if (op == 'N') return v.kind == XV_EMPTY ? 0 : !eq;
        return eq;
    }
    if (v.kind == XV_EMPTY) return 0;
    int c = strcasecmp(buf, rhs);
    switch (op) {
    case '>': return c > 0;
    case '<': return c < 0;
    case 'G': return c >= 0;
    case 'L': return c <= 0;
    default:  return 0;
    }
}

/* Does this cell hold a SUBTOTAL formula? SUBTOTAL ignores nested SUBTOTALs in
 * its range, which is the whole reason the function exists rather than SUM: a
 * grand total can span a column that already contains per-group subtotals
 * without double-counting them. Without this, the classic report layout
 * silently returns twice the right answer. */
static int xlsx_cell_is_subtotal(const XlsxSnapCell *c) {
    if (!c || !c->formula) return 0;
    const char *p = c->formula;
    while (*p == ' ' || *p == '=' || *p == '+') p++;
    return strncasecmp(p, "SUBTOTAL", 8) == 0;
}

static XlsxVal xlsx_call(XlsxEval *ev, const char *raw_name) {
    /* Resolve the on-disk spelling to the function's real name before anything
     * else looks at it, so every dispatch below -- and the unsupported report
     * -- sees XLOOKUP rather than _xlfn.XLOOKUP. */
    const char *name = xlsx_strip_future_prefix(raw_name);
    XlsxVal *args = NULL;
    const XlsxSnapCell **srcs = NULL;
    size_t n = 0, cap = 0;
    int want_srcs = strcmp(name, "SUBTOTAL") == 0;
    /* On entry the current token is the NAME and the input sits at '('. Two
     * advances are needed: one to land ON the paren, one to step PAST it. With
     * only one, the first argument is parsed as a parenthesised expression —
     * which made SUM(B2:B3) silently return B2 alone, a wrong number that looks
     * entirely plausible. */
    xlsx_lex_next(&ev->lx);              /* cur == '(' */
    xlsx_lex_next(&ev->lx);              /* cur == first argument, or ')' */
    /* ARGUMENT BOUNDARIES. A range argument expands to many values, so the flat
     * list alone cannot say which argument a value came from -- and the
     * IF-criteria family is defined by walking two or more ranges IN PARALLEL.
     * argoff[k] is where argument k starts; argoff[argc] is n. */
    size_t *argoff = NULL, argc = 0, argcap = 0;
    /* Per-argument SHAPE. VLOOKUP and friends must index a range by row and
     * column -- "the 15th column of the matched row" -- which a flat list
     * cannot express. Recorded here because only the collector knows it. */
    long *argrows = NULL, *argcols = NULL;
    XlsxRangeDesc *argrange = NULL;
    /* The four functions that address a range BY POSITION read cells directly
     * from the descriptor instead of having the whole rectangle materialised. */
    int lazy = strcmp(name, "VLOOKUP") == 0 || strcmp(name, "HLOOKUP") == 0 ||
               strcmp(name, "INDEX") == 0 || strcmp(name, "MATCH") == 0;
    if (ev->lx.cur.kind != XT_RPAREN) {
        for (;;) {
            if (argc == argcap) {
                argcap = argcap ? argcap * 2 : 8;
                size_t *g = realloc(argoff, (argcap + 1) * sizeof *g);
                if (!g) abort();
                argoff = g;
                long *gr = realloc(argrows, argcap * sizeof *gr);
                long *gc = realloc(argcols, argcap * sizeof *gc);
                XlsxRangeDesc *gd = realloc(argrange, argcap * sizeof *gd);
                if (!gr || !gc || !gd) abort();
                argrows = gr; argcols = gc; argrange = gd;
            }
            argoff[argc] = n;
            argrows[argc] = 0; argcols[argc] = 0;
            memset(&argrange[argc], 0, sizeof argrange[argc]);
            argc++;
            if (ev->lx.cur.kind == XT_COMMA || ev->lx.cur.kind == XT_RPAREN) {
                /* An EMPTY argument -- SUM(B18:B20,) or SUM(1,,2) -- is what
                 * Excel produces when a template's last operand was deleted,
                 * and it contributes an empty value, not an error. Found on
                 * the corpus as a 13-workbook template idiom (2026-08-18);
                 * parsing ')' as an expression answered #VALUE!. */
                if (n == cap) {
                    cap = cap ? cap * 2 : 8;
                    XlsxVal *ga = realloc(args, cap * sizeof *ga);
                    if (!ga) abort();
                    args = ga;
                    if (want_srcs) {
                        const XlsxSnapCell **gs = realloc(srcs, cap * sizeof *gs);
                        if (!gs) abort();
                        srcs = gs;
                    }
                }
                if (want_srcs) srcs[n] = NULL;
                args[n++] = xv_empty();
            } else {
                xlsx_arg_values(ev, &args, want_srcs ? &srcs : NULL, &n, &cap,
                                &argrows[argc - 1], &argcols[argc - 1],
                                &argrange[argc - 1], lazy);
            }
            if (ev->lx.cur.kind != XT_COMMA) break;
            xlsx_lex_next(&ev->lx);
        }
    }
    if (argoff) argoff[argc] = n;
    /* Length of argument k, and its first value -- the two accessors every
     * criteria function below is written in terms of. */
    #define ARG_LEN(k)  ((k) < argc ? argoff[(k) + 1] - argoff[(k)] : 0)
    #define ARG_AT(k,i) (args[argoff[(k)] + (i)])
    /* Row-major within the argument's rectangle. */
    #define ARG_RC(k,r,c) (args[argoff[(k)] + (size_t)((r) * argcols[(k)] + (c))])
    /* One cell of a descriptor-held range, by offset from its top-left. */
    #define RNG_AT(k,r,c) xlsx_range_cell(&argrange[(k)], (r), (c))
    if (ev->lx.cur.kind == XT_RPAREN) xlsx_lex_next(&ev->lx);

    /* An UNASSIGNED marker: the error kind with no allocated text. Filling it
     * in as a real "#NAME?" up front allocated a string that every branch then
     * overwrote -- a leak on every function call, which valgrind caught once
     * workbook recalc made the call count large.
     *
     * It must not be a plain empty value. Empty becomes 0 at the top level, so
     * a branch that failed to assign would turn an unsupported function into a
     * plausible zero -- measured on the corpus, that silently moved 66,000
     * cells out of "unsupported" and inflated agreement by 163,000. The
     * sentinel is resolved back to #NAME? at `done`. */
    XlsxVal out; out.kind = XV_ERR; out.num = 0; out.str = NULL;

    /* Any error among the arguments propagates, which is Excel's rule and the
     * reason an error is its own kind rather than a string. */
    /* The error-CATCHING functions must see their arguments, errors and all;
     * everything else propagates the first error it was handed, which is
     * Excel's rule and the reason an error is its own value kind. */
    int catches_errors = strcmp(name, "IFERROR") == 0 || strcmp(name, "IFNA") == 0 ||
                         strcmp(name, "ISERROR") == 0 || strcmp(name, "ISERR") == 0 ||
                         strcmp(name, "ISNA") == 0 || strcmp(name, "ISBLANK") == 0 ||
                         strcmp(name, "ISNUMBER") == 0 || strcmp(name, "ISTEXT") == 0 ||
                         strcmp(name, "ISNONTEXT") == 0 || strcmp(name, "ISLOGICAL") == 0 ||
                         strcmp(name, "AGGREGATE") == 0 ||
                         /* IF/IFS/SWITCH SELECT one of their arguments, so an
                          * error in a branch they do not take is not their
                          * error. Arguments here are already evaluated -- there
                          * is no lazy branch evaluation -- so without this the
                          * unused branch's error propagates and the cell fails.
                          *
                          * Measured, and it is not an edge case: this is the
                          * dominant cause of the 115,396 new disagreements the
                          * TEXT family exposed. `IF(ISNUMBER(FIND("Pow",F11)),
                          * <uses FIND("-",R11)>, Q11-P11+1)` is an ordinary
                          * shape -- the guard is the whole point of it -- and
                          * while FIND was unimplemented the cell was skipped as
                          * `unsupported` so the bug was invisible. Implementing
                          * FIND made the guard work and the unused branch
                          * legitimately produce #VALUE!, which IF then wrongly
                          * propagated. Each of these still propagates an error
                          * in its own CONDITION, handled at each site. */
                         strcmp(name, "IF") == 0 || strcmp(name, "IFS") == 0 ||
                         strcmp(name, "SWITCH") == 0 ||
                         /* The IF-criteria family examines its ranges
                          * ELEMENT-WISE: an error cell on a row whose criteria
                          * do not match is never looked at, so it must not
                          * poison the call. Found on the corpus (2026-08-18):
                          * SUMIF over a sum range holding 478 dead-lookup
                          * #N/A cells returned #N/A where Excel cached 92,800.
                          * A MATCHED error still propagates, handled in each
                          * body. SUM keeps the blanket rule -- Excel's SUM
                          * over a range with an error is that error. */
                         strcmp(name, "SUMIF") == 0 || strcmp(name, "AVERAGEIF") == 0 ||
                         strcmp(name, "COUNTIF") == 0 || strcmp(name, "SUMIFS") == 0 ||
                         strcmp(name, "AVERAGEIFS") == 0 || strcmp(name, "COUNTIFS") == 0 ||
                         strcmp(name, "MAXIFS") == 0 || strcmp(name, "MINIFS") == 0;
    for (size_t i = 0; i < n && !catches_errors; i++) {
        if (args[i].kind == XV_ERR) {
            out = xv_err(args[i].str);
            goto done;
        }
    }

    if (strcmp(name, "SUM") == 0 || strcmp(name, "AVERAGE") == 0) {
        double total = 0; long cnt = 0;
        for (size_t i = 0; i < n; i++) {
            /* Text and empties are SKIPPED by SUM over a range, not coerced —
             * Excel counts only numbers, and coercing would invent data. */
            if (args[i].kind == XV_NUM || args[i].kind == XV_BOOL) { total += args[i].num; cnt++; }
        }
        if (strcmp(name, "AVERAGE") == 0) {
            out = cnt ? xv_num(total / (double)cnt) : xv_err("#DIV/0!");
        } else {
            out = xv_num(total);
        }
    } else if (strcmp(name, "COUNT") == 0) {
        long cnt = 0;
        for (size_t i = 0; i < n; i++) if (args[i].kind == XV_NUM) cnt++;
        out = xv_num((double)cnt);
    } else if (strcmp(name, "COUNTA") == 0) {
        long cnt = 0;
        for (size_t i = 0; i < n; i++) if (args[i].kind != XV_EMPTY) cnt++;
        out = xv_num((double)cnt);
    } else if (strcmp(name, "MIN") == 0 || strcmp(name, "MAX") == 0) {
        int is_min = strcmp(name, "MIN") == 0;
        double best = 0; int seen = 0;
        for (size_t i = 0; i < n; i++) {
            if (args[i].kind != XV_NUM && args[i].kind != XV_BOOL) continue;
            if (!seen || (is_min ? args[i].num < best : args[i].num > best)) { best = args[i].num; seen = 1; }
        }
        out = xv_num(seen ? best : 0);
    } else if (strcmp(name, "ROUND") == 0 || strcmp(name, "ROUNDUP") == 0 ||
               strcmp(name, "ROUNDDOWN") == 0) {
        double x = 0, digits = 0;
        if (n >= 1 && xlsx_as_num(args[0], &x) && (n < 2 || xlsx_as_num(args[1], &digits))) {
            double scale = pow(10.0, digits);
            double y = x * scale;
            if (strcmp(name, "ROUND") == 0) y = (y < 0) ? -floor(-y + 0.5) : floor(y + 0.5);
            else if (strcmp(name, "ROUNDUP") == 0) y = (y < 0) ? floor(y) : ceil(y);
            else y = (y < 0) ? ceil(y) : floor(y);
            out = xv_num(y / scale);
        } else {
            out = xv_err("#VALUE!");
        }
    } else if (strcmp(name, "ABS") == 0) {
        double x = 0;
        out = (n >= 1 && xlsx_as_num(args[0], &x)) ? xv_num(fabs(x)) : xv_err("#VALUE!");
    } else if (strcmp(name, "IF") == 0) {
        /* The CONDITION's own error is still IF's error -- only the unused
         * branch is excused. Without this, IF(#VALUE!, a, b) would quietly take
         * the else branch and answer b. */
        if (n >= 1 && args[0].kind == XV_ERR) { out = xv_err(args[0].str); goto done; }
        double c = 0;
        int truthy = n >= 1 && xlsx_as_num(args[0], &c) && c != 0;
        if (n >= 3) out = args[truthy ? 1 : 2], args[truthy ? 1 : 2] = xv_empty();
        else if (n == 2) out = truthy ? (args[1]) : xv_bool(0), args[1] = truthy ? xv_empty() : args[1];
        else out = xv_err("#VALUE!");
    } else if (strcmp(name, "IFERROR") == 0) {
        if (n >= 2) {
            if (args[0].kind == XV_ERR) { out = args[1]; args[1] = xv_empty(); }
            else { out = args[0]; args[0] = xv_empty(); }
        } else {
            out = xv_err("#VALUE!");
        }
    } else if (strcmp(name, "TRUE") == 0) {
        out = xv_bool(1);
    } else if (strcmp(name, "FALSE") == 0) {
        out = xv_bool(0);
    } else if (strcmp(name, "SUMIF") == 0 || strcmp(name, "AVERAGEIF") == 0 ||
               strcmp(name, "COUNTIF") == 0) {
        /* The single-criterion forms, whose argument order is the ODD one:
         *     SUMIF(range, criteria, [sum_range])
         * with the aggregated range LAST and optional, where the *IFS forms
         * below put it first and require it. Mixing the two up yields a
         * confident wrong total, so they are implemented separately rather
         * than folded together. */
        char crit[256];
        if (argc < 2) { out = xv_err("#VALUE!"); goto done; }
        xlsx_to_text(ARG_AT(1, 0), crit, sizeof crit);
        /* A criteria that is a reference to an EMPTY CELL is 0 -- Excel's
         * rule, the same one the lookup key follows. Textified naively it is
         * "", which matched every BLANK cell in the range: measured 9,351
         * counted where Excel cached 0 on one Broker-detail workbook. A
         * literal "" criteria is untouched -- that one does match blanks. */
        if (ARG_AT(1, 0).kind == XV_EMPTY) snprintf(crit, sizeof crit, "0");
        size_t rn = ARG_LEN(0);
        int have_agg = argc >= 3;
        double total = 0; long cnt = 0;
        for (size_t i = 0; i < rn; i++) {
            if (!xlsx_criteria_match(ARG_AT(0, i), crit)) continue;
            if (strcmp(name, "COUNTIF") == 0) { cnt++; continue; }
            /* The aggregated cell is the one at the same POSITION in the
             * other range -- by row and column, not by flat offset.
             *
             * Excel anchors sum_range at its TOP-LEFT and reshapes it to the
             * criteria range's shape, so SUMIF($D2:$D95,"x",N2:AQ95) sums
             * N2:N95 and never touches columns O..AQ. Indexing both ranges by
             * a flat row-major offset instead walks the first 94 cells of a
             * 30-column rectangle -- the first three ROWS, spread sideways --
             * and returns a large confident wrong total: measured 608,160
             * against Excel's 1,004 on one corpus workbook.
             *
             * A mismatched sum_range is not a typo, either. It is what Excel
             * produces when a range is dragged or a column inserted, so real
             * files are full of them. */
            XlsxVal a;
            if (!have_agg) {
                a = ARG_AT(0, i);
            } else {
                long cc = argcols[0] > 0 ? argcols[0] : 1;
                long sc = argcols[2] > 0 ? argcols[2] : 1;
                size_t r = (size_t)((long)i / cc), c = (size_t)((long)i % cc);
                size_t j = r * (size_t)sc + c;
                /* Outside the sum_range's own extent there is simply no cell,
                 * which contributes nothing rather than erroring. */
                a = (c < (size_t)sc && j < ARG_LEN(2)) ? ARG_AT(2, j) : xv_empty();
            }
            /* A matched cell that IS an error is Excel's answer for the
             * whole call; only unmatched errors are invisible. */
            if (a.kind == XV_ERR) { out = xv_err(a.str); goto done; }
            if (a.kind == XV_NUM || a.kind == XV_BOOL) { total += a.num; cnt++; }
        }
        if (strcmp(name, "COUNTIF") == 0) out = xv_num((double)cnt);
        else if (strcmp(name, "AVERAGEIF") == 0)
            out = cnt ? xv_num(total / (double)cnt) : xv_err("#DIV/0!");
        else out = xv_num(total);
    } else if (strcmp(name, "SUMIFS") == 0 || strcmp(name, "AVERAGEIFS") == 0 ||
               strcmp(name, "COUNTIFS") == 0 || strcmp(name, "MAXIFS") == 0 ||
               strcmp(name, "MINIFS") == 0) {
        /* The multi-criteria forms. COUNTIFS is pairs only; the rest lead with
         * the range being aggregated:
         *     SUMIFS(sum_range, crit_range1, crit1, crit_range2, crit2, ...)
         *     COUNTIFS(crit_range1, crit1, ...)
         * A row counts only when EVERY criterion matches at that offset. */
        int counting = strcmp(name, "COUNTIFS") == 0;
        size_t first_pair = counting ? 0 : 1;
        if (argc < first_pair + 2 || ((argc - first_pair) % 2) != 0) {
            out = xv_err("#VALUE!"); goto done;
        }
        size_t rows = counting ? ARG_LEN(0) : ARG_LEN(1);
        double total = 0, best = 0; long cnt = 0; int seen = 0;
        int is_max = strcmp(name, "MAXIFS") == 0, is_min = strcmp(name, "MINIFS") == 0;
        for (size_t i = 0; i < rows; i++) {
            int all = 1;
            for (size_t p = first_pair; p + 1 < argc && all; p += 2) {
                char crit[256];
                xlsx_to_text(ARG_AT(p + 1, 0), crit, sizeof crit);
                /* Same empty-cell-criteria-is-0 rule as the SUMIF family. */
                if (ARG_AT(p + 1, 0).kind == XV_EMPTY) snprintf(crit, sizeof crit, "0");
                if (i >= ARG_LEN(p) || !xlsx_criteria_match(ARG_AT(p, i), crit)) all = 0;
            }
            if (!all) continue;
            if (counting) { cnt++; continue; }
            XlsxVal a = i < ARG_LEN(0) ? ARG_AT(0, i) : xv_empty();
            if (a.kind == XV_ERR) { out = xv_err(a.str); goto done; }
            if (a.kind != XV_NUM && a.kind != XV_BOOL) continue;
            total += a.num; cnt++;
            if (!seen || (is_min ? a.num < best : a.num > best)) { best = a.num; seen = 1; }
        }
        if (counting) out = xv_num((double)cnt);
        else if (is_max || is_min) out = xv_num(seen ? best : 0);
        else if (strcmp(name, "AVERAGEIFS") == 0)
            out = cnt ? xv_num(total / (double)cnt) : xv_err("#DIV/0!");
        else out = xv_num(total);
    } else if (strcmp(name, "IFNA") == 0) {
        /* Narrower than IFERROR on purpose: only #N/A is caught, so a genuine
         * #VALUE! still surfaces instead of being swallowed by a lookup guard. */
        if (n >= 2) {
            int is_na = args[0].kind == XV_ERR && args[0].str &&
                        strcmp(args[0].str, "#N/A") == 0;
            size_t take = is_na ? 1 : 0;
            out = args[take];
            args[take] = xv_empty();
        } else out = xv_err("#VALUE!");
    } else if (strcmp(name, "NA") == 0) {
        out = xv_err("#N/A");
    } else if (strcmp(name, "ISNA") == 0 || strcmp(name, "ISERROR") == 0 ||
               strcmp(name, "ISERR") == 0 || strcmp(name, "ISNUMBER") == 0 ||
               strcmp(name, "ISTEXT") == 0 || strcmp(name, "ISNONTEXT") == 0 ||
               strcmp(name, "ISBLANK") == 0 || strcmp(name, "ISLOGICAL") == 0) {
        /* The type predicates. ISNA/ISERROR/ISERR are in the error-catching
         * list above, so they receive an error argument instead of propagating
         * it -- which is the whole point of them. The three differ: ISERROR is
         * any error, ISERR is any error EXCEPT #N/A, and ISNA is only #N/A.
         * A failed lookup wrapped in the wrong one silently changes which
         * failures are hidden. */
        XlsxVal a = n >= 1 ? args[0] : xv_empty();
        int is_err = a.kind == XV_ERR;
        int is_na = is_err && a.str && strcmp(a.str, "#N/A") == 0;
        int r = 0;
        if (strcmp(name, "ISNA") == 0)            r = is_na;
        else if (strcmp(name, "ISERROR") == 0)    r = is_err;
        else if (strcmp(name, "ISERR") == 0)      r = is_err && !is_na;
        else if (strcmp(name, "ISNUMBER") == 0)   r = a.kind == XV_NUM;
        else if (strcmp(name, "ISTEXT") == 0)     r = a.kind == XV_STR;
        else if (strcmp(name, "ISNONTEXT") == 0)  r = a.kind != XV_STR;
        else if (strcmp(name, "ISBLANK") == 0)    r = a.kind == XV_EMPTY;
        else                                      r = a.kind == XV_BOOL;
        out = xv_bool(r);
    } else if (strcmp(name, "AND") == 0 || strcmp(name, "OR") == 0 ||
               strcmp(name, "NOT") == 0) {
        /* Added when the COMPILER's oracle tier caught the two disagreeing:
         * xlsx.to_sql lowered AND to SQL while the evaluator still reported it
         * as unimplemented, so the compiled column and the interpreted column
         * differed on every row. That divergence is exactly what the oracle
         * exists to find, and it is the reason the compiler is checked against
         * the interpreter rather than against a golden. */
        if (strcmp(name, "NOT") == 0) {
            double x = 0;
            out = (n >= 1 && xlsx_as_num(args[0], &x)) ? xv_bool(x == 0) : xv_err("#VALUE!");
        } else {
            int is_and = strcmp(name, "AND") == 0;
            int acc = is_and ? 1 : 0;
            long seen = 0;
            for (size_t i = 0; i < n; i++) {
                /* Text and empties are IGNORED by AND/OR, not treated as
                 * false -- Excel's rule, and the difference shows up whenever
                 * a range with blanks is passed. */
                if (args[i].kind != XV_NUM && args[i].kind != XV_BOOL) continue;
                seen++;
                int t = args[i].num != 0;
                if (is_and) acc = acc && t; else acc = acc || t;
            }
            out = seen ? xv_bool(acc) : xv_err("#VALUE!");
        }
    } else if (strcmp(name, "XOR") == 0) {
        long t = 0;
        for (size_t i = 0; i < n; i++) {
            double x = 0;
            if (xlsx_as_num(args[i], &x) && x != 0) t++;
        }
        out = xv_bool((int)(t & 1));
    } else if (strcmp(name, "IFS") == 0) {
        /* Condition/value pairs, first true wins. No else branch: Excel returns
         * #N/A when nothing matches, which authors emulate with a final TRUE. */
        out = xv_err("#N/A");
        for (size_t i = 0; i + 1 < n; i += 2) {
            double c = 0;
            /* A CONDITION that is an error is IFS's error, the same rule IF
             * follows; only an unused RESULT is excused. */
            if (args[i].kind == XV_ERR) { out = xv_err(args[i].str); goto done; }
            if (xlsx_as_num(args[i], &c) && c != 0) {
                out = args[i + 1]; args[i + 1] = xv_empty();
                break;
            }
        }
    } else if (strcmp(name, "SWITCH") == 0) {
        /* SWITCH(expr, v1, r1, v2, r2, ..., [default]) -- a trailing odd
         * argument is the default. */
        out = xv_err("#N/A");
        /* The SUBJECT's error is SWITCH's error; an unused result's is not. */
        if (n >= 1 && args[0].kind == XV_ERR) { out = xv_err(args[0].str); goto done; }
        char want[256];
        xlsx_to_text(n ? args[0] : xv_empty(), want, sizeof want);
        size_t i = 1;
        int matched = 0;
        for (; i + 1 < n; i += 2) {
            char have[256];
            xlsx_to_text(args[i], have, sizeof have);
            if (strcasecmp(want, have) == 0) {
                out = args[i + 1]; args[i + 1] = xv_empty();
                matched = 1;
                break;
            }
        }
        if (!matched && n >= 2 && ((n - 1) % 2) == 1) {
            out = args[n - 1]; args[n - 1] = xv_empty();
        }
    } else if (strcmp(name, "CONCAT") == 0 || strcmp(name, "CONCATENATE") == 0) {
        /* CONCAT takes ranges; CONCATENATE (the older name) takes single
         * values. Both flatten to the same list here, so one body serves. */
        size_t len = 0;
        char *buf = malloc(1); buf[0] = '\0';
        for (size_t i = 0; i < n; i++) {
            char piece[256];
            xlsx_to_text(args[i], piece, sizeof piece);
            size_t pl = strlen(piece);
            char *g = realloc(buf, len + pl + 1);
            if (!g) abort();
            buf = g;
            memcpy(buf + len, piece, pl + 1);
            len += pl;
        }
        out = xv_str(buf);
        free(buf);
    } else if (strcmp(name, "TEXTJOIN") == 0) {
        /* TEXTJOIN(delimiter, ignore_empty, text...) */
        if (argc < 3) { out = xv_err("#VALUE!"); goto done; }
        char delim[128];
        xlsx_to_text(ARG_AT(0, 0), delim, sizeof delim);
        double ig = 0;
        xlsx_as_num(ARG_AT(1, 0), &ig);
        size_t len = 0;
        char *buf = malloc(1); buf[0] = '\0';
        int first = 1;
        for (size_t k = 2; k < argc; k++) {
            for (size_t i = 0; i < ARG_LEN(k); i++) {
                XlsxVal v = ARG_AT(k, i);
                if (ig != 0 && v.kind == XV_EMPTY) continue;
                char piece[256];
                xlsx_to_text(v, piece, sizeof piece);
                if (ig != 0 && !*piece) continue;
                size_t dl = first ? 0 : strlen(delim), pl = strlen(piece);
                char *g = realloc(buf, len + dl + pl + 1);
                if (!g) abort();
                buf = g;
                if (dl) { memcpy(buf + len, delim, dl); len += dl; }
                memcpy(buf + len, piece, pl + 1);
                len += pl;
                first = 0;
            }
        }
        out = xv_str(buf);
        free(buf);
    } else if (strcmp(name, "VLOOKUP") == 0 || strcmp(name, "HLOOKUP") == 0) {
        /* VLOOKUP(value, table, index, [range_lookup]) -- the workhorse, and
         * the dominant consumer of cross-sheet ranges in the corpus.
         *
         * THE DEFAULT IS THE DANGEROUS PART. Omitting the 4th argument means
         * APPROXIMATE match, not exact: the table is assumed sorted ascending
         * and the largest value not greater than the lookup wins. Treating a
         * missing argument as exact would turn a legitimate approximate lookup
         * into #N/A, and treating an exact request as approximate would return
         * a confidently wrong neighbouring row. Both directions are silent, so
         * both are implemented rather than one being assumed. */
        int vert = strcmp(name, "VLOOKUP") == 0;
        double idx = 0, approx = 1;
        if (argc < 3 || !xlsx_as_num(ARG_AT(2, 0), &idx)) { out = xv_err("#VALUE!"); goto done; }
        if (argc >= 4) {
            double a = 0;
            if (xlsx_as_num(ARG_AT(3, 0), &a)) approx = (a != 0);
        }
        if (!argrange[1].is_range) { out = xv_err("#REF!"); goto done; }
        long rows = argrows[1], cols = argcols[1];
        long span = vert ? rows : cols;
        if (idx < 1 || (vert ? idx > cols : idx > rows)) { out = xv_err("#REF!"); goto done; }
        char want[256];
        xlsx_to_text(ARG_AT(0, 0), want, sizeof want);
        double wnum = 0;
        int want_num = ARG_AT(0, 0).kind == XV_NUM || ARG_AT(0, 0).kind == XV_BOOL;
        if (want_num) wnum = ARG_AT(0, 0).num;
        /* An EMPTY-CELL key is the number 0 -- Excel's rule, and real
         * workbooks lean on it: the corpus's DYNEGY-ICE family keeps a
         * sentinel row (0 -> "No Activity") precisely so unfilled keys
         * resolve to it. The empty STRING is NOT 0 and stays a text key. */
        if (ARG_AT(0, 0).kind == XV_EMPTY) { want_num = 1; wnum = 0; }
        long hit = -1;
        for (long i = 0; i < span; i++) {
            XlsxVal key = vert ? RNG_AT(1, i, 0) : RNG_AT(1, 0, i);
            int num_key = key.kind == XV_NUM || key.kind == XV_BOOL;
            if (want_num && num_key) {
                if (approx) { if (key.num <= wnum) hit = i; else { xv_free(key); break; } }
                else if (key.num == wnum) { hit = i; xv_free(key); break; }
            } else if (!want_num && key.kind != XV_EMPTY) {
                char have[256];
                xlsx_to_text(key, have, sizeof have);
                int cmp = strcasecmp(have, want);
                if (approx) { if (cmp <= 0) hit = i; else { xv_free(key); break; } }
                else if (cmp == 0) { hit = i; xv_free(key); break; }
            }
            xv_free(key);
        }
        if (hit < 0) { out = xv_err("#N/A"); goto done; }
        out = vert ? RNG_AT(1, hit, (long)idx - 1) : RNG_AT(1, (long)idx - 1, hit);
    } else if (strcmp(name, "INDEX") == 0) {
        /* INDEX(range, row, [col]). A one-dimensional range takes a single
         * ordinal, which is how INDEX/MATCH pairs are usually written. */
        long rows = argrows[0], cols = argcols[0];
        double rr = 0, cc = 0;
        if (argc < 2 || !argrange[0].is_range) { out = xv_err("#REF!"); goto done; }
        xlsx_as_num(ARG_AT(1, 0), &rr);
        if (argc >= 3) xlsx_as_num(ARG_AT(2, 0), &cc);
        long r0, c0;
        if (argc >= 3) { r0 = (long)rr - 1; c0 = (long)cc - 1; }
        else if (rows == 1) { r0 = 0; c0 = (long)rr - 1; }
        else { r0 = (long)rr - 1; c0 = 0; }
        if (r0 < 0 || c0 < 0 || r0 >= rows || c0 >= cols) { out = xv_err("#REF!"); goto done; }
        out = RNG_AT(0, r0, c0);
    } else if (strcmp(name, "MATCH") == 0) {
        /* MATCH(value, range, [type]). Type 1 (the DEFAULT) is "largest value
         * <= lookup, assuming ascending order"; 0 is exact; -1 is descending.
         * Same trap as VLOOKUP: the default is not exact. */
        double type = 1;
        if (argc < 2 || !argrange[1].is_range) { out = xv_err("#N/A"); goto done; }
        if (argc >= 3) xlsx_as_num(ARG_AT(2, 0), &type);
        char want[256];
        xlsx_to_text(ARG_AT(0, 0), want, sizeof want);
        double wnum = 0;
        int want_num = ARG_AT(0, 0).kind == XV_NUM || ARG_AT(0, 0).kind == XV_BOOL;
        if (want_num) wnum = ARG_AT(0, 0).num;
        /* Same empty-cell-is-0 rule as VLOOKUP above. */
        if (ARG_AT(0, 0).kind == XV_EMPTY) { want_num = 1; wnum = 0; }
        long span = argrows[1] * argcols[1];
        long hit = -1;
        for (long i = 0; i < span; i++) {
            long rr2 = argcols[1] == 1 ? i : 0, cc2 = argcols[1] == 1 ? 0 : i;
            if (argrows[1] > 1 && argcols[1] > 1) { rr2 = i / argcols[1]; cc2 = i % argcols[1]; }
            XlsxVal key = RNG_AT(1, rr2, cc2);
            int num_key = key.kind == XV_NUM || key.kind == XV_BOOL;
            if (type == 0) {
                if (want_num && num_key) { if (key.num == wnum) { hit = i; xv_free(key); break; } }
                else if (!want_num && key.kind != XV_EMPTY) {
                    char have[256];
                    xlsx_to_text(key, have, sizeof have);
                    if (strcasecmp(have, want) == 0) { hit = i; xv_free(key); break; }
                }
            } else if (type > 0) {
                if (want_num && num_key) { if (key.num <= wnum) hit = i; else { xv_free(key); break; } }
            } else {
                if (want_num && num_key) { if (key.num >= wnum) hit = i; else { xv_free(key); break; } }
            }
            xv_free(key);
        }
        out = hit < 0 ? xv_err("#N/A") : xv_num((double)hit + 1);
    } else if (strcmp(name, "XLOOKUP") == 0 || strcmp(name, "XMATCH") == 0) {
        /* XLOOKUP(lookup, lookup_array, return_array, [if_not_found])
         * XMATCH(lookup, lookup_array)
         *
         * Only EXACT match is implemented -- which is XLOOKUP's default, unlike
         * VLOOKUP's. The approximate and binary-search modes take a match_mode
         * argument; rather than ignore it and return a plausible neighbour,
         * anything other than exact is refused by name below. */
        int is_match = strcmp(name, "XMATCH") == 0;
        if (argc < 2) { out = xv_err("#VALUE!"); goto done; }
        double mode = 0;
        size_t mode_arg = is_match ? 2 : 3;
        int has_mode = 0;
        if (!is_match && argc >= 5) { xlsx_as_num(ARG_AT(4, 0), &mode); has_mode = 1; }
        if (is_match && argc >= 3) { xlsx_as_num(ARG_AT(mode_arg, 0), &mode); has_mode = 1; }
        if (has_mode && mode != 0) {
            xlsx_refuse_name(ev, "%s (match_mode %g)", name, mode);
            out = xv_err("#NAME?");
            goto done;
        }
        char want[256];
        xlsx_to_text(ARG_AT(0, 0), want, sizeof want);
        size_t ln = ARG_LEN(1);
        long hit = -1;
        for (size_t i = 0; i < ln; i++) {
            char have[256];
            xlsx_to_text(ARG_AT(1, i), have, sizeof have);
            if (strcasecmp(want, have) == 0) { hit = (long)i; break; }
        }
        if (hit < 0) {
            /* XLOOKUP's 4th argument is the not-found value; without one both
             * functions give #N/A. */
            if (!is_match && argc >= 4) { out = ARG_AT(3, 0); ARG_AT(3, 0) = xv_empty(); }
            else out = xv_err("#N/A");
        } else if (is_match) {
            out = xv_num((double)hit + 1);        /* 1-based, like MATCH */
        } else if (argc >= 3 && (size_t)hit < ARG_LEN(2)) {
            out = ARG_AT(2, (size_t)hit); ARG_AT(2, (size_t)hit) = xv_empty();
        } else {
            out = xv_err("#REF!");
        }
    } else if (strcmp(name, "SUBTOTAL") == 0) {
        /* SUBTOTAL(function_num, ref1, ...). Rank 2 in the corpus build order
         * (+316 fully-recalculable workbooks, docs/xlsx_design.md §13.I).
         *
         * Measured in the corpus before implementing: 399 workbooks use it,
         * and the function_num histogram is 9 (SUM) 34,571 uses, 3 (COUNTA)
         * 3,651, 1 (AVERAGE) 402, 5 (MIN) 200, 4 (MAX) 100 -- and NOTHING in
         * the 101-111 range, which postdates this 2001 corpus. Both families
         * are implemented anyway; 101-111 costs one comparison once the row's
         * hidden flag is carried on the cell.
         *
         * THE ONE GENUINE AMBIGUITY, stated rather than papered over: 1-11
         * include manually hidden rows but exclude rows hidden by an active
         * FILTER, and the file format records both as hidden="1". We include
         * them, which is right for manual hiding and wrong under a live
         * filter. At most 47 corpus workbooks have both an autoFilter and a
         * hidden row anywhere, so the exposure is small and measurable -- and
         * because these workbooks carry Excel's own cached values, xlsx.check
         * over the corpus reports how often it actually bites, rather than
         * leaving it a matter of opinion. */
        double fn = 0;
        if (n < 1 || !xlsx_as_num(args[0], &fn)) {
            out = xv_err("#VALUE!");
        } else {
            int code = (int)fn;
            int skip_hidden = code > 100;
            int op = skip_hidden ? code - 100 : code;
            if (op < 1 || op > 11) {
                out = xv_err("#VALUE!");
            } else {
                double total = 0, best = 0, prod = 1;
                long cnt = 0, cnt_all = 0;
                int seen = 0;
                /* Two accumulators for the variance/stdev family, which needs
                 * the mean before it can sum squared deviations; a second pass
                 * over the kept values is cheaper than storing them. */
                double sum_for_mean = 0; long n_for_mean = 0;
                for (size_t i = 1; i < n; i++) {
                    const XlsxSnapCell *sc = srcs ? srcs[i] : NULL;
                    if (skip_hidden && sc && sc->hidden) continue;
                    if (xlsx_cell_is_subtotal(sc)) continue;
                    if (args[i].kind != XV_EMPTY) cnt_all++;      /* COUNTA */
                    if (args[i].kind != XV_NUM && args[i].kind != XV_BOOL) continue;
                    double x = args[i].num;
                    total += x; cnt++;
                    prod *= x;
                    sum_for_mean += x; n_for_mean++;
                    if (!seen || (op == 5 ? x < best : x > best)) { best = x; seen = 1; }
                }
                switch (op) {
                case 1:  out = cnt ? xv_num(total / (double)cnt) : xv_err("#DIV/0!"); break;
                case 2:  out = xv_num((double)cnt); break;          /* COUNT   */
                case 3:  out = xv_num((double)cnt_all); break;      /* COUNTA  */
                case 4:  out = xv_num(seen ? best : 0); break;      /* MAX     */
                case 5:  out = xv_num(seen ? best : 0); break;      /* MIN     */
                case 6:  out = xv_num(cnt ? prod : 0); break;       /* PRODUCT */
                case 9:  out = xv_num(total); break;                /* SUM     */
                case 7: case 8: case 10: case 11: {
                    /* STDEV(7)/STDEVP(8)/VAR(10)/VARP(11). Sample forms divide
                     * by n-1 and need at least two values. */
                    int sample = (op == 7 || op == 10);
                    if (n_for_mean < (sample ? 2 : 1)) { out = xv_err("#DIV/0!"); break; }
                    double mean = sum_for_mean / (double)n_for_mean;
                    double ss = 0;
                    for (size_t i = 1; i < n; i++) {
                        const XlsxSnapCell *sc = srcs ? srcs[i] : NULL;
                        if (skip_hidden && sc && sc->hidden) continue;
                        if (xlsx_cell_is_subtotal(sc)) continue;
                        if (args[i].kind != XV_NUM && args[i].kind != XV_BOOL) continue;
                        double d = args[i].num - mean;
                        ss += d * d;
                    }
                    double denom = sample ? (double)(n_for_mean - 1) : (double)n_for_mean;
                    double var = ss / denom;
                    out = (op == 7 || op == 8) ? xv_num(sqrt(var)) : xv_num(var);
                    break;
                }
                default: out = xv_err("#VALUE!"); break;
                }
            }
        }
    } else if (strcmp(name, "MEDIAN") == 0 || strcmp(name, "PERCENTILE") == 0 ||
               strcmp(name, "PERCENTILE.INC") == 0 || strcmp(name, "QUARTILE") == 0 ||
               strcmp(name, "QUARTILE.INC") == 0 || strcmp(name, "SMALL") == 0 ||
               strcmp(name, "LARGE") == 0) {
        /* Order statistics. The 2010 renames (PERCENTILE -> PERCENTILE.INC and
         * kin) are the SAME function under a new name -- Excel split each into
         * .INC/.EXC and kept the old spelling as the inclusive one -- so they
         * share a body rather than being reimplemented. */
        size_t rn = ARG_LEN(0);
        double *v = malloc((rn ? rn : 1) * sizeof *v);
        if (!v) abort();
        size_t m = 0;
        for (size_t i = 0; i < rn; i++)
            if (ARG_AT(0, i).kind == XV_NUM || ARG_AT(0, i).kind == XV_BOOL)
                v[m++] = ARG_AT(0, i).num;
        if (!m) { free(v); out = xv_err("#NUM!"); goto done; }
        for (size_t i = 1; i < m; i++) {           /* insertion sort: m is small */
            double x = v[i]; size_t j = i;
            while (j && v[j - 1] > x) { v[j] = v[j - 1]; j--; }
            v[j] = x;
        }
        double p = 0.5;
        int ok = 1;
        if (strcmp(name, "MEDIAN") == 0) p = 0.5;
        else if (strncmp(name, "QUARTILE", 8) == 0) {
            double q = 0;
            if (argc < 2 || !xlsx_as_num(ARG_AT(1, 0), &q) || q < 0 || q > 4) ok = 0;
            p = q / 4.0;
        } else if (strcmp(name, "SMALL") == 0 || strcmp(name, "LARGE") == 0) {
            double k = 0;
            if (argc < 2 || !xlsx_as_num(ARG_AT(1, 0), &k) || k < 1 || k > (double)m) ok = 0;
            else {
                size_t idx = strcmp(name, "SMALL") == 0 ? (size_t)k - 1 : m - (size_t)k;
                out = xv_num(v[idx]);
                free(v);
                goto done;
            }
        } else {
            if (argc < 2 || !xlsx_as_num(ARG_AT(1, 0), &p) || p < 0 || p > 1) ok = 0;
        }
        if (!ok) { free(v); out = xv_err("#NUM!"); goto done; }
        /* Inclusive percentile: linear interpolation between order statistics. */
        double pos = p * (double)(m - 1);
        size_t lo = (size_t)floor(pos);
        double frac = pos - (double)lo;
        double res = (lo + 1 < m) ? v[lo] + frac * (v[lo + 1] - v[lo]) : v[m - 1];
        free(v);
        out = xv_num(res);
    } else if (strcmp(name, "STDEV") == 0 || strcmp(name, "STDEV.S") == 0 ||
               strcmp(name, "STDEVP") == 0 || strcmp(name, "STDEV.P") == 0 ||
               strcmp(name, "VAR") == 0 || strcmp(name, "VAR.S") == 0 ||
               strcmp(name, "VARP") == 0 || strcmp(name, "VAR.P") == 0) {
        /* Sample forms divide by n-1, population forms by n. STDEV.S/STDEV.P
         * are the 2010 renames of STDEV/STDEVP. */
        int pop = strcmp(name, "STDEVP") == 0 || strcmp(name, "STDEV.P") == 0 ||
                  strcmp(name, "VARP") == 0 || strcmp(name, "VAR.P") == 0;
        int want_sd = strncmp(name, "STDEV", 5) == 0;
        double sum = 0; long cnt = 0;
        for (size_t i = 0; i < n; i++)
            if (args[i].kind == XV_NUM || args[i].kind == XV_BOOL) { sum += args[i].num; cnt++; }
        if (cnt < (pop ? 1 : 2)) { out = xv_err("#DIV/0!"); goto done; }
        double mean = sum / (double)cnt, ss = 0;
        for (size_t i = 0; i < n; i++)
            if (args[i].kind == XV_NUM || args[i].kind == XV_BOOL) {
                double d0 = args[i].num - mean; ss += d0 * d0;
            }
        double var = ss / (double)(pop ? cnt : cnt - 1);
        out = xv_num(want_sd ? sqrt(var) : var);
    } else if (strcmp(name, "RANK") == 0 || strcmp(name, "RANK.EQ") == 0) {
        /* RANK.EQ is the 2010 rename of RANK. Order 0 (default) ranks
         * descending, anything else ascending; ties share the better rank. */
        double x = 0, order = 0;
        if (argc < 2 || !xlsx_as_num(ARG_AT(0, 0), &x)) { out = xv_err("#VALUE!"); goto done; }
        if (argc >= 3) xlsx_as_num(ARG_AT(2, 0), &order);
        long better = 0, found = 0;
        for (size_t i = 0; i < ARG_LEN(1); i++) {
            XlsxVal c = ARG_AT(1, i);
            if (c.kind != XV_NUM && c.kind != XV_BOOL) continue;
            if (c.num == x) found = 1;
            if (order == 0 ? c.num > x : c.num < x) better++;
        }
        out = found ? xv_num((double)better + 1) : xv_err("#N/A");
    } else if (strcmp(name, "AGGREGATE") == 0) {
        /* AGGREGATE(fn, options, range...) -- SUBTOTAL's successor, adding
         * ERROR SKIPPING via the options argument, which is why it is in the
         * error-catching list above. Options 2/3/6/7 ignore errors; the
         * reference forms (fn 14-19) take an extra k argument and are refused
         * by name rather than approximated. */
        double fn = 0, opt = 0;
        if (argc < 3 || !xlsx_as_num(ARG_AT(0, 0), &fn) || !xlsx_as_num(ARG_AT(1, 0), &opt)) {
            out = xv_err("#VALUE!"); goto done;
        }
        int op = (int)fn;
        if (op > 13) {
            xlsx_refuse_name(ev, "AGGREGATE (function %d)", op);
            out = xv_err("#NAME?");
            goto done;
        }
        int o = (int)opt;
        int skip_err = (o == 2 || o == 3 || o == 6 || o == 7);
        double total = 0, best = 0, prod = 1;
        long cnt = 0, cnt_all = 0; int seen = 0;
        for (size_t k = 2; k < argc; k++) {
            for (size_t i = 0; i < ARG_LEN(k); i++) {
                XlsxVal a = ARG_AT(k, i);
                if (a.kind == XV_ERR) {
                    if (skip_err) continue;
                    out = xv_err(a.str); goto done;
                }
                if (a.kind != XV_EMPTY) cnt_all++;
                if (a.kind != XV_NUM && a.kind != XV_BOOL) continue;
                total += a.num; cnt++; prod *= a.num;
                if (!seen || (op == 5 ? a.num < best : a.num > best)) { best = a.num; seen = 1; }
            }
        }
        switch (op) {
        case 1:  out = cnt ? xv_num(total / (double)cnt) : xv_err("#DIV/0!"); break;
        case 2:  out = xv_num((double)cnt); break;
        case 3:  out = xv_num((double)cnt_all); break;
        case 4:  case 5: out = xv_num(seen ? best : 0); break;
        case 6:  out = xv_num(cnt ? prod : 0); break;
        case 9:  out = xv_num(total); break;
        default:
            xlsx_refuse_name(ev, "AGGREGATE (function %d)", op);
            out = xv_err("#NAME?");
            break;
        }
    } else if (strcmp(name, "TEXTBEFORE") == 0 || strcmp(name, "TEXTAFTER") == 0) {
        char hay[512], nee[256];
        if (argc < 2) { out = xv_err("#VALUE!"); goto done; }
        xlsx_to_text(ARG_AT(0, 0), hay, sizeof hay);
        xlsx_to_text(ARG_AT(1, 0), nee, sizeof nee);
        const char *at = *nee ? strstr(hay, nee) : NULL;
        if (!at) { out = xv_err("#N/A"); goto done; }
        if (strcmp(name, "TEXTBEFORE") == 0) {
            size_t len = (size_t)(at - hay);
            char *b = malloc(len + 1);
            memcpy(b, hay, len); b[len] = '\0';
            out = xv_str(b); free(b);
        } else {
            out = xv_str(at + strlen(nee));
        }
    } else if (strcmp(name, "ISOWEEKNUM") == 0) {
        /* ISO 8601: week 1 is the one containing the first Thursday, and weeks
         * start on Monday. Computed by shifting to that week's Thursday, which
         * avoids the year-boundary special cases entirely. */
        double s = 0;
        if (n < 1 || !xlsx_as_serial(args[0], &s)) { out = xv_err("#VALUE!"); goto done; }
        long ser = (long)floor(s);
        long dow_mon = ((ser - 1) % 7 + 7) % 7;      /* 0=Sun */
        long iso_dow = dow_mon == 0 ? 7 : dow_mon;   /* 1=Mon .. 7=Sun */
        long thursday = ser - iso_dow + 4;
        long y, m, d;
        if (!xlsx_civil_from_serial((double)thursday, &y, &m, &d)) { out = xv_err("#NUM!"); goto done; }
        double jan1 = xlsx_serial_from_civil(y, 1, 1);
        out = xv_num(floor(((double)thursday - jan1) / 7.0) + 1);
    } else if (strcmp(name, "NETWORKDAYS") == 0) {
        /* Whole weekdays between two dates, inclusive, less any listed
         * holidays that fall on a weekday inside the range. */
        double a = 0, b = 0;
        if (argc < 2 || !xlsx_as_serial(ARG_AT(0, 0), &a) || !xlsx_as_serial(ARG_AT(1, 0), &b)) {
            out = xv_err("#VALUE!"); goto done;
        }
        long s0 = (long)floor(a), s1 = (long)floor(b), sign = 1;
        if (s0 > s1) { long t = s0; s0 = s1; s1 = t; sign = -1; }
        long days = 0;
        for (long k = s0; k <= s1; k++) {
            long dow = ((k - 1) % 7 + 7) % 7;        /* 0=Sun, 6=Sat */
            if (dow == 0 || dow == 6) continue;
            int holiday = 0;
            for (size_t h = 2; h < argc && !holiday; h++)
                for (size_t i = 0; i < ARG_LEN(h); i++) {
                    double hv = 0;
                    if (xlsx_as_serial(ARG_AT(h, i), &hv) && (long)floor(hv) == k) { holiday = 1; break; }
                }
            if (!holiday) days++;
        }
        out = xv_num((double)(days * sign));
    } else if (strcmp(name, "YEARFRAC") == 0) {
        /* Day-count conventions. Basis 0 (US 30/360) is the default and the one
         * amortization schedules use; 2 and 3 are simple actual/360 and
         * actual/365; 4 is the European 30/360.
         *
         * Basis 1 (actual/actual) is REFUSED rather than approximated: its
         * denominator rule is intricate and getting it subtly wrong produces a
         * plausible interest figure, which is precisely the failure this module
         * refuses to make. */
        double a = 0, b = 0, basis = 0;
        if (argc < 2 || !xlsx_as_serial(ARG_AT(0, 0), &a) || !xlsx_as_serial(ARG_AT(1, 0), &b)) {
            out = xv_err("#VALUE!"); goto done;
        }
        if (argc >= 3) xlsx_as_num(ARG_AT(2, 0), &basis);
        long s0 = (long)floor(a), s1 = (long)floor(b);
        if (s0 > s1) { long t = s0; s0 = s1; s1 = t; }
        long y1, m1, d1, y2, m2, d2;
        if (!xlsx_civil_from_serial((double)s0, &y1, &m1, &d1) ||
            !xlsx_civil_from_serial((double)s1, &y2, &m2, &d2)) { out = xv_err("#NUM!"); goto done; }
        int ib = (int)basis;
        if (ib == 0 || ib == 4) {
            if (ib == 0) {
                if (d1 == 31) d1 = 30;
                if (d2 == 31 && d1 >= 30) d2 = 30;
            } else {
                if (d1 == 31) d1 = 30;
                if (d2 == 31) d2 = 30;
            }
            double days = (double)((y2 - y1) * 360 + (m2 - m1) * 30 + (d2 - d1));
            out = xv_num(days / 360.0);
        } else if (ib == 2 || ib == 3) {
            out = xv_num((double)(s1 - s0) / (ib == 2 ? 360.0 : 365.0));
        } else {
            xlsx_refuse_name(ev, "YEARFRAC (basis %d)", ib);
            out = xv_err("#NAME?");
        }
    } else if (strcmp(name, "EOMONTH") == 0 || strcmp(name, "EDATE") == 0) {
        /* EOMONTH(start, months) / EDATE(start, months). Day-count work is what
         * amortization schedules are made of, so these matter more for CECL
         * than their corpus frequency suggests (§13.G).
         *
         * Both are month arithmetic on a SERIAL, which means converting back to
         * a civil date, shifting, and converting forward -- adding 30*months
         * would drift, and drift in a payment schedule is silent. */
        double s = 0, mo = 0;
        if (argc < 2 || !xlsx_as_serial(ARG_AT(0, 0), &s) || !xlsx_as_num(ARG_AT(1, 0), &mo)) {
            out = xv_err("#VALUE!"); goto done;
        }
        long y, m, d;
        if (!xlsx_civil_from_serial(floor(s), &y, &m, &d)) { out = xv_err("#NUM!"); goto done; }
        long total = (y * 12 + (m - 1)) + (long)mo;
        long ny = total / 12, nm = total % 12;
        if (nm < 0) { nm += 12; ny -= 1; }
        nm += 1;
        long last = xlsx_days_in_month(ny, (unsigned)nm);
        long nd = strcmp(name, "EOMONTH") == 0 ? last : (d < last ? d : last);
        double ser = xlsx_serial_from_civil(ny, (unsigned)nm, (unsigned)nd);
        out = ser < 0 ? xv_err("#NUM!") : xv_num(ser);
    } else if (strcmp(name, "DAYS") == 0) {
        double a = 0, b = 0;
        if (argc >= 2 && xlsx_as_serial(ARG_AT(0, 0), &a) && xlsx_as_serial(ARG_AT(1, 0), &b))
            out = xv_num(floor(a) - floor(b));
        else out = xv_err("#VALUE!");
    } else if (strcmp(name, "YEAR") == 0 || strcmp(name, "MONTH") == 0 ||
               strcmp(name, "DAY") == 0) {
        double s = 0;
        long y, m, d;
        if (n >= 1 && xlsx_as_serial(args[0], &s) && xlsx_civil_from_serial(floor(s), &y, &m, &d)) {
            out = xv_num(strcmp(name, "YEAR") == 0 ? (double)y
                       : strcmp(name, "MONTH") == 0 ? (double)m : (double)d);
        } else out = xv_err("#VALUE!");
    } else if (strcmp(name, "DATE") == 0) {
        double y = 0, m = 0, d = 0;
        if (n >= 3 && xlsx_as_num(args[0], &y) && xlsx_as_num(args[1], &m) &&
            xlsx_as_num(args[2], &d)) {
            /* Excel normalises out-of-range months and days, which is how
             * DATE(y, m+1, 0) is used to mean "last day of month m". */
            long total = ((long)y * 12) + ((long)m - 1);
            long ny = total / 12, nm = total % 12;
            if (nm < 0) { nm += 12; ny -= 1; }
            double ser = xlsx_serial_from_civil(ny, (unsigned)nm + 1, 1);
            out = ser < 0 ? xv_err("#NUM!") : xv_num(ser + ((long)d - 1));
        } else out = xv_err("#VALUE!");
    } else if (strcmp(name, "WEEKDAY") == 0) {
        /* Serial 1 (1900-01-01) was a Sunday, so type 1 (Sun=1) is
         * ((serial - 1) mod 7) + 1 -- and the 1900 leap-year bug does not
         * disturb it, because the phantom day shifts every later serial by
         * exactly one whole day. */
        double s = 0, type = 1;
        if (n < 1 || !xlsx_as_serial(args[0], &s)) { out = xv_err("#VALUE!"); goto done; }
        if (n >= 2) xlsx_as_num(args[1], &type);
        long ser = (long)floor(s);
        long dow = ((ser - 1) % 7 + 7) % 7;         /* 0 = Sunday */
        switch ((int)type) {
        case 1:  out = xv_num((double)(dow + 1)); break;            /* Sun=1 */
        case 2:  out = xv_num((double)((dow + 6) % 7 + 1)); break;  /* Mon=1 */
        case 3:  out = xv_num((double)((dow + 6) % 7)); break;      /* Mon=0 */
        default: out = xv_err("#NUM!"); break;
        }
    } else if (strcmp(name, "NOW") == 0) {
        /* VOLATILE. Measured on the Enron corpus this is the single largest
         * coverage win available -- present in 16.3% of formula-bearing
         * workbooks, and 1,099 of them become fully recalculable the moment it
         * exists (docs/xlsx_design.md §13.I). It is also nearly free.
         *
         * The catch, which is real and permanent: implementing it makes those
         * workbooks recalculable while making them UNVERIFIABLE against their
         * cached values, since the cache dates from whenever Excel last
         * calculated. xlsx.check must keep skipping it -- xlsx_is_volatile
         * above is what enforces that, and it already listed NOW before NOW
         * could be evaluated at all. */
        out = xv_num(xlsx_now_serial());
    } else if (strcmp(name, "TODAY") == 0) {
        /* The date with the time fraction discarded. floor, not truncation:
         * they differ for pre-epoch serials, and floor is what Excel's INT
         * does. */
        out = xv_num(floor(xlsx_now_serial()));
    /* ---- the TEXT family --------------------------------------------------
     *
     * Added 2026-08-15 because the corpus said so, and said something I had
     * assumed away. `xlsx.check` counts an `unsupported` cell but until today
     * did not record WHICH function it refused; once it did, the ranking over
     * 15,870 workbooks put FIND at 240,587 blocked cells and LEFT at 207,757 --
     * ordinary text functions, not the lookup and aggregate work that was next
     * on the roadmap, which the same measurement showed affects ~14k cells.
     *
     * All positions are 1-BASED and measured in characters, per Excel. */
    } else if (strcmp(name, "LEN") == 0) {
        if (n < 1) { out = xv_err("#VALUE!"); goto done; }
        char *t = xlsx_text_dup(args[0]);
        out = xv_num((double)xlsx_cp_len(t));
        free(t);
    } else if (strcmp(name, "LEFT") == 0 || strcmp(name, "RIGHT") == 0) {
        if (n < 1) { out = xv_err("#VALUE!"); goto done; }
        double cnt = 1;                       /* Excel's default is one char */
        if (n >= 2 && !xlsx_as_num(args[1], &cnt)) { out = xv_err("#VALUE!"); goto done; }
        if (cnt < 0) { out = xv_err("#VALUE!"); goto done; }
        char *t = xlsx_text_dup(args[0]);
        size_t total = xlsx_cp_len(t), want = (size_t)cnt;
        if (want > total) want = total;
        size_t from = strcmp(name, "LEFT") == 0 ? 0 : total - want;
        size_t b0 = xlsx_cp_off(t, from), b1 = xlsx_cp_off(t, from + want);
        char *r = malloc(b1 - b0 + 1);
        if (!r) abort();
        memcpy(r, t + b0, b1 - b0); r[b1 - b0] = '\0';
        out = xv_str(r); free(r); free(t);
    } else if (strcmp(name, "MID") == 0) {
        double start = 0, cnt = 0;
        if (n < 3 || !xlsx_as_num(args[1], &start) || !xlsx_as_num(args[2], &cnt)) {
            out = xv_err("#VALUE!"); goto done;
        }
        /* Excel: start < 1 is an error, not a clamp -- a caller who computed a
         * zero or negative start has a bug, and silently reading from the
         * beginning would hide it. */
        if (start < 1 || cnt < 0) { out = xv_err("#VALUE!"); goto done; }
        char *t = xlsx_text_dup(args[0]);
        size_t total = xlsx_cp_len(t), from = (size_t)start - 1;
        if (from >= total) { out = xv_str(""); free(t); goto done; }
        size_t want = (size_t)cnt;
        if (from + want > total) want = total - from;
        size_t b0 = xlsx_cp_off(t, from), b1 = xlsx_cp_off(t, from + want);
        char *r = malloc(b1 - b0 + 1);
        if (!r) abort();
        memcpy(r, t + b0, b1 - b0); r[b1 - b0] = '\0';
        out = xv_str(r); free(r); free(t);
    } else if (strcmp(name, "FIND") == 0 || strcmp(name, "SEARCH") == 0) {
        /* FIND is case-SENSITIVE, SEARCH is case-insensitive. Both are 1-based
         * and both return #VALUE! when the needle is absent -- NOT 0, which is
         * why callers wrap them in IFERROR so often. */
        if (n < 2) { out = xv_err("#VALUE!"); goto done; }
        int fold = strcmp(name, "SEARCH") == 0;
        char *nee = xlsx_text_dup(args[0]);
        char *hay = xlsx_text_dup(args[1]);
        double startd = 1;
        if (n >= 3 && !xlsx_as_num(args[2], &startd)) {
            free(nee); free(hay); out = xv_err("#VALUE!"); goto done;
        }
        if (startd < 1) { free(nee); free(hay); out = xv_err("#VALUE!"); goto done; }
        size_t total = xlsx_cp_len(hay);
        size_t from_cp = (size_t)startd - 1;
        if (from_cp > total) { free(nee); free(hay); out = xv_err("#VALUE!"); goto done; }
        /* SEARCH supports * and ? wildcards in Excel. Rather than answer a
         * wildcard query as if it were literal -- which returns a plausible
         * position for the wrong reason -- it is refused by name, the same rule
         * the rest of the module follows. */
        if (fold && (strchr(nee, '*') || strchr(nee, '?'))) {
            free(nee); free(hay);
            xlsx_refuse_name(ev, "SEARCH with wildcards");
            out = xv_err("#NAME?"); goto done;
        }
        const char *base = hay + xlsx_cp_off(hay, from_cp);
        const char *at = fold ? xlsx_stristr(base, nee) : strstr(base, nee);
        if (!at) { out = xv_err("#VALUE!"); }
        else {
            /* Byte offset back to a character position, since the answer is
             * fed straight into MID by essentially every caller. */
            size_t bytes = (size_t)(at - hay);
            char save = hay[bytes]; hay[bytes] = '\0';
            out = xv_num((double)xlsx_cp_len(hay) + 1);
            hay[bytes] = save;
        }
        free(nee); free(hay);
    } else if (strcmp(name, "TRIM") == 0) {
        /* Excel's TRIM is not just a strip: it also collapses runs of interior
         * spaces to one. That is the behaviour reports depend on when cleaning
         * fixed-width exports, so a plain strip would be subtly wrong. */
        if (n < 1) { out = xv_err("#VALUE!"); goto done; }
        char *t = xlsx_text_dup(args[0]);
        char *r = malloc(strlen(t) + 1);
        if (!r) abort();
        size_t w = 0; int seen_space = 0, started = 0;
        for (const char *p = t; *p; p++) {
            if (*p == ' ') { seen_space = 1; continue; }
            if (started && seen_space) r[w++] = ' ';
            r[w++] = *p; started = 1; seen_space = 0;
        }
        r[w] = '\0';
        out = xv_str(r); free(r); free(t);
    } else if (strcmp(name, "SUBSTITUTE") == 0) {
        if (n < 3) { out = xv_err("#VALUE!"); goto done; }
        char *t = xlsx_text_dup(args[0]);
        char *o = xlsx_text_dup(args[1]);
        char *w = xlsx_text_dup(args[2]);
        double which = 0;
        int one_only = 0;
        if (n >= 4) {
            if (!xlsx_as_num(args[3], &which) || which < 1) {
                free(t); free(o); free(w); out = xv_err("#VALUE!"); goto done;
            }
            one_only = 1;
        }
        if (!*o) { out = xv_str(t); free(t); free(o); free(w); goto done; }
        size_t ol = strlen(o), wl = strlen(w), cap = strlen(t) + 1, len = 0, hit = 0;
        char *r = malloc(cap);
        if (!r) abort();
        for (const char *p = t; *p; ) {
            if (strncmp(p, o, ol) == 0) {
                hit++;
                if (!one_only || hit == (size_t)which) {
                    if (len + wl + 1 > cap) { cap = (len + wl + 1) * 2; r = realloc(r, cap); if (!r) abort(); }
                    memcpy(r + len, w, wl); len += wl; p += ol; continue;
                }
            }
            if (len + 2 > cap) { cap = (len + 2) * 2; r = realloc(r, cap); if (!r) abort(); }
            r[len++] = *p++;
        }
        r[len] = '\0';
        out = xv_str(r);
        free(r); free(t); free(o); free(w);
    } else if (strcmp(name, "REPLACE") == 0) {
        double start = 0, cnt = 0;
        if (n < 4 || !xlsx_as_num(args[1], &start) || !xlsx_as_num(args[2], &cnt)) {
            out = xv_err("#VALUE!"); goto done;
        }
        if (start < 1 || cnt < 0) { out = xv_err("#VALUE!"); goto done; }
        char *t = xlsx_text_dup(args[0]);
        char *w = xlsx_text_dup(args[3]);
        size_t total = xlsx_cp_len(t), from = (size_t)start - 1;
        if (from > total) from = total;
        size_t upto = from + (size_t)cnt;
        if (upto > total) upto = total;
        size_t b0 = xlsx_cp_off(t, from), b1 = xlsx_cp_off(t, upto), wl = strlen(w);
        size_t tail = strlen(t) - b1;
        char *r = malloc(b0 + wl + tail + 1);
        if (!r) abort();
        memcpy(r, t, b0);
        memcpy(r + b0, w, wl);
        memcpy(r + b0 + wl, t + b1, tail);
        r[b0 + wl + tail] = '\0';
        out = xv_str(r); free(r); free(t); free(w);
    } else if (strcmp(name, "REPT") == 0) {
        double times = 0;
        if (n < 2 || !xlsx_as_num(args[1], &times) || times < 0) { out = xv_err("#VALUE!"); goto done; }
        char *t = xlsx_text_dup(args[0]);
        size_t tl = strlen(t), k = (size_t)times;
        /* Excel caps a cell at 32,767 characters; refuse rather than allocate
         * something enormous from a mistyped count. */
        if (tl && k > 32767 / (tl ? tl : 1)) { free(t); out = xv_err("#VALUE!"); goto done; }
        char *r = malloc(tl * k + 1);
        if (!r) abort();
        for (size_t i = 0; i < k; i++) memcpy(r + i * tl, t, tl);
        r[tl * k] = '\0';
        out = xv_str(r); free(r); free(t);
    } else if (strcmp(name, "UPPER") == 0 || strcmp(name, "LOWER") == 0 ||
               strcmp(name, "PROPER") == 0) {
        if (n < 1) { out = xv_err("#VALUE!"); goto done; }
        char *t = xlsx_text_dup(args[0]);
        int up = strcmp(name, "UPPER") == 0, proper = strcmp(name, "PROPER") == 0;
        int boundary = 1;
        for (char *p = t; *p; p++) {
            unsigned char c = (unsigned char)*p;
            if (proper) {
                if (isalpha(c)) { *p = (char)(boundary ? toupper(c) : tolower(c)); boundary = 0; }
                else boundary = 1;
            } else {
                *p = (char)(up ? toupper(c) : tolower(c));
            }
        }
        out = xv_str(t); free(t);
    } else if (strcmp(name, "EXACT") == 0) {
        if (n < 2) { out = xv_err("#VALUE!"); goto done; }
        char *a = xlsx_text_dup(args[0]), *b = xlsx_text_dup(args[1]);
        out = xv_bool(strcmp(a, b) == 0);
        free(a); free(b);
    } else if (strcmp(name, "CHAR") == 0) {
        double c = 0;
        if (n < 1 || !xlsx_as_num(args[0], &c) || c < 1 || c > 255) { out = xv_err("#VALUE!"); goto done; }
        char b[2] = { (char)(int)c, '\0' };
        out = xv_str(b);
    } else if (strcmp(name, "CODE") == 0) {
        if (n < 1) { out = xv_err("#VALUE!"); goto done; }
        char *t = xlsx_text_dup(args[0]);
        out = *t ? xv_num((double)(unsigned char)*t) : xv_err("#VALUE!");
        free(t);
    } else if (strcmp(name, "VALUE") == 0) {
        if (n < 1) { out = xv_err("#VALUE!"); goto done; }
        double d = 0;
        out = xlsx_as_num(args[0], &d) ? xv_num(d) : xv_err("#VALUE!");
    } else if (strcmp(name, "T") == 0) {
        /* The text of a value if it IS text, empty otherwise -- not a
         * conversion. */
        out = (n >= 1 && args[0].kind == XV_STR) ? xv_str(args[0].str ? args[0].str : "") : xv_str("");

    /* ---- the MATH family --------------------------------------------------
     * Ranked the same way: LN 48,767 blocked cells, EXP 38,315, SQRT 29,312. */
    } else if (strcmp(name, "SQRT") == 0) {
        double x = 0;
        if (n < 1 || !xlsx_as_num(args[0], &x)) { out = xv_err("#VALUE!"); goto done; }
        out = x < 0 ? xv_err("#NUM!") : xv_num(sqrt(x));
    } else if (strcmp(name, "EXP") == 0) {
        double x = 0;
        out = (n >= 1 && xlsx_as_num(args[0], &x)) ? xv_num(exp(x)) : xv_err("#VALUE!");
    } else if (strcmp(name, "LN") == 0 || strcmp(name, "LOG10") == 0) {
        double x = 0;
        if (n < 1 || !xlsx_as_num(args[0], &x)) { out = xv_err("#VALUE!"); goto done; }
        out = x <= 0 ? xv_err("#NUM!")
                     : xv_num(strcmp(name, "LN") == 0 ? log(x) : log10(x));
    } else if (strcmp(name, "LOG") == 0) {
        double x = 0, base = 10;               /* Excel's LOG defaults to 10 */
        if (n < 1 || !xlsx_as_num(args[0], &x)) { out = xv_err("#VALUE!"); goto done; }
        if (n >= 2 && !xlsx_as_num(args[1], &base)) { out = xv_err("#VALUE!"); goto done; }
        out = (x <= 0 || base <= 0 || base == 1) ? xv_err("#NUM!") : xv_num(log(x) / log(base));
    } else if (strcmp(name, "POWER") == 0) {
        double x = 0, y = 0;
        if (n < 2 || !xlsx_as_num(args[0], &x) || !xlsx_as_num(args[1], &y)) {
            out = xv_err("#VALUE!"); goto done;
        }
        double r = pow(x, y);
        out = isfinite(r) ? xv_num(r) : xv_err("#NUM!");
    } else if (strcmp(name, "INT") == 0) {
        /* FLOOR, not truncation: INT(-1.5) is -2 in Excel. The two agree for
         * positives, which is why getting it wrong survives casual testing. */
        double x = 0;
        out = (n >= 1 && xlsx_as_num(args[0], &x)) ? xv_num(floor(x)) : xv_err("#VALUE!");
    } else if (strcmp(name, "TRUNC") == 0) {
        double x = 0, digits = 0;
        if (n < 1 || !xlsx_as_num(args[0], &x)) { out = xv_err("#VALUE!"); goto done; }
        if (n >= 2 && !xlsx_as_num(args[1], &digits)) { out = xv_err("#VALUE!"); goto done; }
        double scale = pow(10, digits);
        out = xv_num(trunc(x * scale) / scale);
    } else if (strcmp(name, "MOD") == 0) {
        /* Excel's MOD takes the sign of the DIVISOR, like Python and unlike
         * C's fmod: MOD(-3, 2) is 1, fmod(-3, 2) is -1. Financial models use it
         * for cyclical period arithmetic where a negative result silently shifts
         * everything by a period. */
        double a = 0, b = 0;
        if (n < 2 || !xlsx_as_num(args[0], &a) || !xlsx_as_num(args[1], &b)) {
            out = xv_err("#VALUE!"); goto done;
        }
        out = b == 0 ? xv_err("#DIV/0!") : xv_num(a - b * floor(a / b));
    } else if (strcmp(name, "SIGN") == 0) {
        double x = 0;
        out = (n >= 1 && xlsx_as_num(args[0], &x)) ? xv_num(x > 0 ? 1 : (x < 0 ? -1 : 0))
                                                   : xv_err("#VALUE!");
    } else if (strcmp(name, "PI") == 0) {
        out = xv_num(3.14159265358979323846);
    } else if (strcmp(name, "CEILING") == 0 || strcmp(name, "FLOOR") == 0) {
        /* Excel's CEILING/FLOOR round to a MULTIPLE of `significance`, not to an
         * integer -- CEILING(2.1, 0.5) is 2.5. Defaulting significance to 1
         * would quietly turn these into ceil/floor. */
        double x = 0, sig = 0;
        if (n < 2 || !xlsx_as_num(args[0], &x) || !xlsx_as_num(args[1], &sig)) {
            out = xv_err("#VALUE!"); goto done;
        }
        if (sig == 0) { out = xv_num(0); goto done; }
        if (x > 0 && sig < 0) { out = xv_err("#NUM!"); goto done; }
        out = xv_num(strcmp(name, "CEILING") == 0 ? ceil(x / sig) * sig : floor(x / sig) * sig);
    } else if (strcmp(name, "CEILING.MATH") == 0 || strcmp(name, "FLOOR.MATH") == 0) {
        /* The modern replacements, and NOT aliases of CEILING/FLOOR: here
         * significance is OPTIONAL (default 1) and a third `mode` argument
         * decides how negatives go. Excel writes these prefixed as
         * `_xlfn.CEILING.MATH`, and LibreOffice rewrites a bare CEILING into
         * one on export, so a reader that only knew the legacy names would
         * refuse a formula the user typed as plain CEILING.
         *
         * Negatives are the whole reason the pair exists. CEILING.MATH(-2.1)
         * is -2 (toward zero) by default and -3 with a non-zero mode; FLOOR.MATH
         * is the mirror. Treating them as the legacy functions would answer one
         * of those two wrongly and look right on every positive input. */
        int up = strcmp(name, "CEILING.MATH") == 0;
        double x = 0, sig = 1, mode = 0;
        if (n < 1 || !xlsx_as_num(args[0], &x)) { out = xv_err("#VALUE!"); goto done; }
        if (n >= 2 && !xlsx_as_num(args[1], &sig))  { out = xv_err("#VALUE!"); goto done; }
        if (n >= 3 && !xlsx_as_num(args[2], &mode)) { out = xv_err("#VALUE!"); goto done; }
        if (sig == 0 || x == 0) { out = xv_num(0); goto done; }
        sig = fabs(sig);                     /* the sign of significance is ignored */
        double q = x / sig, r;
        /* For a positive number both functions do the obvious thing. For a
         * NEGATIVE number the default (mode 0) is CEILING toward zero and FLOOR
         * away from zero, and a non-zero mode swaps that. Written as one
         * condition because the two functions are exact mirrors. */
        int toward_zero_default = (x > 0 || mode == 0);
        if (up) r = toward_zero_default ? ceil(q)  : floor(q);
        else    r = toward_zero_default ? floor(q) : ceil(q);
        out = xv_num(r * sig);
    } else if (strcmp(name, "PRODUCT") == 0) {
        double acc = 1; int any = 0;
        for (size_t i = 0; i < n; i++) {
            double v = 0;
            if (args[i].kind == XV_EMPTY) continue;
            if (!xlsx_as_num(args[i], &v)) continue;   /* text is skipped, as SUM does */
            acc *= v; any = 1;
        }
        out = xv_num(any ? acc : 0);
    } else if (strcmp(name, "SUMPRODUCT") == 0) {
        /* Elementwise product of equal-length ranges, summed. Ranges of
         * different lengths are #VALUE! in Excel rather than zero-padded, and
         * that refusal matters: a mismatched pair is a mis-specified formula,
         * and padding it produces a total that looks right. */
        if (argc < 1) { out = xv_err("#VALUE!"); goto done; }
        size_t len = ARG_LEN(0);
        for (size_t k = 1; k < argc; k++) {
            if (ARG_LEN(k) != len) { out = xv_err("#VALUE!"); goto done; }
        }
        double total = 0;
        for (size_t i = 0; i < len; i++) {
            double prod = 1;
            for (size_t k = 0; k < argc; k++) {
                double v = 0;
                /* Non-numeric entries count as zero, per Excel. */
                if (!xlsx_as_num(ARG_AT(k, i), &v)) v = 0;
                prod *= v;
            }
            total += prod;
        }
        out = xv_num(total);

    /* ---- clock parts ------------------------------------------------------
     * The date parts (YEAR/MONTH/DAY) already existed; the time parts did not,
     * and HOUR alone blocked 27,518 cells. All three read the FRACTION of the
     * serial, so they work on a bare time value as well as a timestamp. */
    } else if (strcmp(name, "HOUR") == 0 || strcmp(name, "MINUTE") == 0 ||
               strcmp(name, "SECOND") == 0) {
        double s = 0;
        if (n < 1 || !xlsx_as_serial(args[0], &s)) { out = xv_err("#VALUE!"); goto done; }
        double frac = s - floor(s);
        /* Rounded to the nearest second before splitting: a serial is a binary
         * fraction of a day, so 13:30:00 can arrive as ...29.9999997 and
         * truncating would report 29 seconds. */
        long secs = (long)floor(frac * 86400.0 + 0.5);
        if (secs >= 86400) secs = 86399;
        if (strcmp(name, "HOUR") == 0)        out = xv_num((double)(secs / 3600));
        else if (strcmp(name, "MINUTE") == 0) out = xv_num((double)((secs / 60) % 60));
        else                                  out = xv_num((double)(secs % 60));
    } else if (strcmp(name, "TIME") == 0) {
        double h = 0, m = 0, sec = 0;
        if (n < 3 || !xlsx_as_num(args[0], &h) || !xlsx_as_num(args[1], &m) ||
            !xlsx_as_num(args[2], &sec)) { out = xv_err("#VALUE!"); goto done; }
        double total = h * 3600 + m * 60 + sec;
        /* Excel wraps past 24h rather than erroring. */
        double day = 86400.0;
        total = gb_fmod(total, day);
        if (total < 0) total += day;
        out = xv_num(total / day);
    } else {
        /* REFUSE LOUDLY. In a financial model a plausible wrong number is worse
         * than a failure, so an unimplemented function is reported by name
         * rather than defaulted to zero (§13.G). */
        xlsx_refuse_name(ev, "%s", name);
        out = xv_err("#NAME?");
    }

done:
    /* Nothing assigned a result: the function is not implemented. */
    if (out.kind == XV_ERR && !out.str) out = xv_err("#NAME?");
    for (size_t i = 0; i < n; i++) xv_free(args[i]);
    free(args);
    free(srcs);   /* borrowed pointers into the snapshot; only the array is ours */
    free(argoff);
    free(argrows);
    free(argcols);
    free(argrange);
    #undef RNG_AT
    #undef ARG_RC
    #undef ARG_LEN
    #undef ARG_AT
    return out;
}

static XlsxVal xlsx_primary(XlsxEval *ev) {
    if (ev->depth++ > 64) return xv_err("#VALUE!");
    /* Same reason as in xlsx_call: an allocated placeholder that every arm
     * overwrites is a per-token leak. The default arm sets the error. */
    XlsxVal v = xv_empty();
    switch (ev->lx.cur.kind) {
    case XT_NUM: v = xv_num(ev->lx.cur.num); xlsx_lex_next(&ev->lx); break;
    case XT_STR: v = xv_str(ev->lx.cur.text); xlsx_lex_next(&ev->lx); break;
    case XT_ERRLIT: v = xv_err(ev->lx.cur.text); xlsx_lex_next(&ev->lx); break;
    case XT_REF: {
        char ref[128], sheet[128];
        int ext = ev->lx.cur.external;
        snprintf(ref, sizeof ref, "%s", ev->lx.cur.text);
        snprintf(sheet, sizeof sheet, "%s", ev->lx.cur.sheet);
        xlsx_lex_next(&ev->lx);
        /* A COLON here is a RANGE in a SCALAR position -- the argument
         * collector consumes whole-argument ranges before expression parsing
         * ever starts, so any range that reaches a primary is one being used
         * as a value: implicit intersection. */
        if (ev->lx.cur.kind == XT_COLON) {
            xlsx_lex_next(&ev->lx);
            if (xlsx_range_endpoint(&ev->lx.cur)) {
                v = xlsx_intersect_range(ev, sheet, ext, ref, ev->lx.cur.text);
                xlsx_lex_next(&ev->lx);
            } else {
                v = xv_err("#VALUE!");
            }
            break;
        }
        v = xlsx_cell_value_in(ev, sheet, ext, ref);
        break;
    }
    case XT_NAME: {
        char nm[128];
        size_t i = 0;
        for (; ev->lx.cur.text[i] && i < sizeof nm - 1; i++) nm[i] = (char)toupper((unsigned char)ev->lx.cur.text[i]);
        nm[i] = '\0';
        if (strcmp(nm, "TRUE") == 0) { v = xv_bool(1); xlsx_lex_next(&ev->lx); break; }
        if (strcmp(nm, "FALSE") == 0) { v = xv_bool(0); xlsx_lex_next(&ev->lx); break; }
        /* A BARE name -- no '(' follows -- that the lexer did not splice: an
         * unknown (or cycle-capped) defined name. Excel's answer is #NAME?.
         * It must not fall into xlsx_call, which advances twice expecting a
         * paren and eats the tokens after the name; and it is reported BY
         * NAME, because dying anonymously as #VALUE! is what kept this whole
         * class off the roadmap -- the blockers ranking counts refusals by
         * the name refused, and this path never recorded one. */
        if (!xlsx_next_is_lparen(&ev->lx)) {
            xlsx_refuse_name(ev, "defined name %s", ev->lx.cur.text);
            v = xv_err("#NAME?");
            xlsx_lex_next(&ev->lx);
            break;
        }
        v = xlsx_call(ev, nm);
        break;
    }
    case XT_LPAREN:
        xlsx_lex_next(&ev->lx);
        v = xlsx_expr(ev);
        if (ev->lx.cur.kind == XT_RPAREN) xlsx_lex_next(&ev->lx);
        break;
    case XT_OP:
        if (strcmp(ev->lx.cur.text, "-") == 0) {
            xlsx_lex_next(&ev->lx);
            XlsxVal inner = xlsx_primary(ev);
            double d = 0;
            v = xlsx_as_num(inner, &d) ? xv_num(-d) : xv_err("#VALUE!");
            xv_free(inner);
        } else if (strcmp(ev->lx.cur.text, "+") == 0) {
            xlsx_lex_next(&ev->lx);
            v = xlsx_primary(ev);
        }
        break;
    /* Nothing a primary can start with: an error, not an empty value,
     * so a malformed formula never reads as a blank cell. */
    default: v = xv_err("#VALUE!"); break;
    }
    /* Postfix percent binds tighter than any infix operator. */
    while (ev->lx.cur.kind == XT_OP && strcmp(ev->lx.cur.text, "%") == 0) {
        double d = 0;
        if (xlsx_as_num(v, &d)) { xv_free(v); v = xv_num(d / 100.0); }
        xlsx_lex_next(&ev->lx);
    }
    ev->depth--;
    return v;
}

static XlsxVal xlsx_power(XlsxEval *ev) {
    XlsxVal a = xlsx_primary(ev);
    while (ev->lx.cur.kind == XT_OP && strcmp(ev->lx.cur.text, "^") == 0) {
        xlsx_lex_next(&ev->lx);
        XlsxVal b = xlsx_primary(ev);
        double x = 0, y = 0;
        XlsxVal r = (a.kind == XV_ERR) ? xv_err(a.str) : (b.kind == XV_ERR) ? xv_err(b.str)
                  : (xlsx_as_num(a, &x) && xlsx_as_num(b, &y)) ? xv_num(pow(x, y)) : xv_err("#VALUE!");
        xv_free(a); xv_free(b);
        a = r;
    }
    return a;
}

static XlsxVal xlsx_term(XlsxEval *ev) {
    XlsxVal a = xlsx_power(ev);
    while (ev->lx.cur.kind == XT_OP &&
           (strcmp(ev->lx.cur.text, "*") == 0 || strcmp(ev->lx.cur.text, "/") == 0)) {
        int div = ev->lx.cur.text[0] == '/';
        xlsx_lex_next(&ev->lx);
        XlsxVal b = xlsx_power(ev);
        double x = 0, y = 0;
        XlsxVal r;
        if (a.kind == XV_ERR) r = xv_err(a.str);
        else if (b.kind == XV_ERR) r = xv_err(b.str);
        else if (!xlsx_as_num(a, &x) || !xlsx_as_num(b, &y)) r = xv_err("#VALUE!");
        else if (div && y == 0) r = xv_err("#DIV/0!");
        else r = xv_num(div ? x / y : x * y);
        xv_free(a); xv_free(b);
        a = r;
    }
    return a;
}

static XlsxVal xlsx_arith(XlsxEval *ev) {
    XlsxVal a = xlsx_term(ev);
    while (ev->lx.cur.kind == XT_OP &&
           (strcmp(ev->lx.cur.text, "+") == 0 || strcmp(ev->lx.cur.text, "-") == 0)) {
        int sub = ev->lx.cur.text[0] == '-';
        xlsx_lex_next(&ev->lx);
        XlsxVal b = xlsx_term(ev);
        double x = 0, y = 0;
        XlsxVal r;
        if (a.kind == XV_ERR) r = xv_err(a.str);
        else if (b.kind == XV_ERR) r = xv_err(b.str);
        else if (!xlsx_as_num(a, &x) || !xlsx_as_num(b, &y)) r = xv_err("#VALUE!");
        else r = xv_num(sub ? x - y : x + y);
        xv_free(a); xv_free(b);
        a = r;
    }
    return a;
}

static XlsxVal xlsx_concat(XlsxEval *ev) {
    XlsxVal a = xlsx_arith(ev);
    while (ev->lx.cur.kind == XT_OP && strcmp(ev->lx.cur.text, "&") == 0) {
        xlsx_lex_next(&ev->lx);
        XlsxVal b = xlsx_arith(ev);
        XlsxVal r;
        if (a.kind == XV_ERR) r = xv_err(a.str);
        else if (b.kind == XV_ERR) r = xv_err(b.str);
        else {
            char sa[256], sb[256], joined[512];
            xlsx_to_text(a, sa, sizeof sa);
            xlsx_to_text(b, sb, sizeof sb);
            snprintf(joined, sizeof joined, "%s%s", sa, sb);
            r = xv_str(joined);
        }
        xv_free(a); xv_free(b);
        a = r;
    }
    return a;
}

static XlsxVal xlsx_expr(XlsxEval *ev) {
    XlsxVal a = xlsx_concat(ev);
    while (ev->lx.cur.kind == XT_OP &&
           (strcmp(ev->lx.cur.text, "=") == 0 || strcmp(ev->lx.cur.text, "<>") == 0 ||
            strcmp(ev->lx.cur.text, "<") == 0 || strcmp(ev->lx.cur.text, ">") == 0 ||
            strcmp(ev->lx.cur.text, "<=") == 0 || strcmp(ev->lx.cur.text, ">=") == 0)) {
        /* one of the six above, so one or two bytes */
        char op[4];
        size_t oplen = strlen(ev->lx.cur.text);
        memcpy(op, ev->lx.cur.text, oplen < sizeof op ? oplen : sizeof op - 1);
        op[oplen < sizeof op ? oplen : sizeof op - 1] = '\0';
        xlsx_lex_next(&ev->lx);
        XlsxVal b = xlsx_concat(ev);
        XlsxVal r;
        if (a.kind == XV_ERR) r = xv_err(a.str);
        else if (b.kind == XV_ERR) r = xv_err(b.str);
        else {
            int cmp = 0;
            double x = 0, y = 0;
            if (a.kind == XV_STR || b.kind == XV_STR) {
                char sa[256], sb[256];
                xlsx_to_text(a, sa, sizeof sa);
                xlsx_to_text(b, sb, sizeof sb);
                cmp = strcmp(sa, sb);
            } else {
                xlsx_as_num(a, &x); xlsx_as_num(b, &y);
                cmp = (x < y) ? -1 : (x > y) ? 1 : 0;
            }
            int res = 0;
            if (!strcmp(op, "=")) res = cmp == 0;
            else if (!strcmp(op, "<>")) res = cmp != 0;
            else if (!strcmp(op, "<")) res = cmp < 0;
            else if (!strcmp(op, ">")) res = cmp > 0;
            else if (!strcmp(op, "<=")) res = cmp <= 0;
            else if (!strcmp(op, ">=")) res = cmp >= 0;
            r = xv_bool(res);
        }
        xv_free(a); xv_free(b);
        a = r;
    }
    return a;
}

/* ==================================================== THE FORMULA COMPILER
 *
 * docs/xlsx_design.md §7. A business user's COLUMN formula is not a million
 * cell evaluations -- it is one transformation over a column. So this lowers
 * `IF(C2>0.05, B2*0.02, 0)` to `CASE WHEN rate > 0.05 THEN balance * 0.02 ELSE
 * 0 END` and lets the database run it once over the whole table.
 *
 * It is a SECOND PASS over the same lexer as the evaluator, with the same
 * precedence chain, emitting text instead of computing values. Sharing the
 * lexer is the point: a compiler that parsed the dialect slightly differently
 * from the interpreter would disagree with it on inputs neither test covers,
 * and the interpreter is the oracle this is checked against.
 *
 * WHAT IT REFUSES, AND WHY EACH REFUSAL EXISTS. §7's promise is deliberately
 * narrow: lower the column-formula subset business users actually write, and
 * refuse the rest with a diagnostic rather than fall back to per-row
 * evaluation. The refusals are not gaps to be quietly widened later --
 *
 *   * A COLUMN RANGE (B2:B99) is an AGGREGATE, not a row expression. SUM over
 *     it changes cardinality, so lowering it as if it were a row-wise sum
 *     would produce a confident wrong number. A ROW range (B2:D2) is fine and
 *     expands to its columns.
 *   * A REFERENCE TO ANOTHER ROW is a window function. Treating B3 as "this
 *     row's B" inside a formula written on row 2 is silently wrong.
 *   * VLOOKUP / SUMIF and friends lower to joins and filtered aggregates --
 *     real work, and out of this phase.
 *   * A VOLATILE function has no set-based meaning at all.
 *   * A CROSS-SHEET reference needs the other sheet as a table.
 */

typedef struct {
    XlsxLex lx;
    Value mapping;            /* record: column letter -> SQL name, ref -> constant */
    long row;                 /* the row every relative reference must be on */
    int have_row;
    int failed;
    char reason[256];
    char *out;
    size_t len, cap;
} XlsxSql;

static void xsql_put(XlsxSql *g, const char *s) {
    size_t n = strlen(s);
    if (g->len + n + 1 > g->cap) {
        g->cap = (g->len + n + 1) * 2;
        char *grow = realloc(g->out, g->cap);
        if (!grow) abort();
        g->out = grow;
    }
    memcpy(g->out + g->len, s, n + 1);
    g->len += n;
}

static void xsql_fail(XlsxSql *g, const char *fmt, const char *what) {
    if (g->failed) return;
    g->failed = 1;
    snprintf(g->reason, sizeof g->reason, fmt, what);
}

/* A record field, or NULL. */
static const Value *xsql_lookup(const Value *rec, const char *key) {
    if (!rec || rec->kind != VALUE_RECORD) return NULL;
    for (size_t i = 0; i < rec->as.record.count; i++) {
        if (record_name_is(&rec->as.record.fields[i], key)) {
            return rec->as.record.fields[i].value;
        }
    }
    return NULL;
}

/* Emit one cell reference. A relative reference becomes the mapped SQL column;
 * a reference the mapping gives a VALUE for becomes that literal, which is how
 * a `$F$1` factor cell is folded in. */
static void xsql_ref(XlsxSql *g, const char *ref) {
    const Value *lit = xsql_lookup(&g->mapping, ref);
    if (lit) {                                  /* a named constant cell */
        char buf[64];
        if (lit->kind == VALUE_NUMBER) {
            snprintf(buf, sizeof buf, "%.15g", lit->as.num.value);
            xsql_put(g, buf);
        } else {
            xsql_put(g, "'");
            xsql_put(g, lit->kind == VALUE_STRING ? lit->as.string : "");
            xsql_put(g, "'");
        }
        return;
    }
    long col = 0, row = 0;
    if (!xlsx_parse_ref(ref, &col, &row)) {
        xsql_fail(g, "cannot lower reference %s", ref);
        return;
    }
    /* Every relative reference must name the SAME row -- the row the formula
     * is written on. A different row is a window function, not a column
     * expression, and pretending otherwise is silently wrong. */
    if (!g->have_row) { g->row = row; g->have_row = 1; }
    else if (row != g->row) {
        xsql_fail(g, "%s refers to another row: that is a window function, not a column expression", ref);
        return;
    }
    char letter[8];
    size_t li = 0;
    long c = col + 1;
    while (c > 0 && li < sizeof letter - 1) {
        letter[li++] = (char)('A' + (c - 1) % 26);
        c = (c - 1) / 26;
    }
    letter[li] = '\0';
    for (size_t i = 0; i < li / 2; i++) {
        char t = letter[i]; letter[i] = letter[li - 1 - i]; letter[li - 1 - i] = t;
    }
    const Value *name = xsql_lookup(&g->mapping, letter);
    if (!name || name->kind != VALUE_STRING) {
        xsql_fail(g, "no column mapped for %s", letter);
        return;
    }
    xsql_put(g, "\"");
    xsql_put(g, name->as.string);
    xsql_put(g, "\"");
}

static void xsql_expr(XlsxSql *g);

static void xsql_primary(XlsxSql *g) {
    if (g->failed) return;
    switch (g->lx.cur.kind) {
    case XT_NUM: {
        char buf[64];
        snprintf(buf, sizeof buf, "%.15g", g->lx.cur.num);
        xsql_put(g, buf);
        xlsx_lex_next(&g->lx);
        return;
    }
    case XT_STR: {
        /* '' is SQL's escape for a quote, same as Excel's for its own. */
        xsql_put(g, "'");
        for (const char *p = g->lx.cur.text; *p; p++) {
            if (*p == '\'') xsql_put(g, "'");
            char one[2] = { *p, '\0' };
            xsql_put(g, one);
        }
        xsql_put(g, "'");
        xlsx_lex_next(&g->lx);
        return;
    }
    case XT_LPAREN:
        xsql_put(g, "(");
        xlsx_lex_next(&g->lx);
        xsql_expr(g);
        if (g->lx.cur.kind == XT_RPAREN) xlsx_lex_next(&g->lx);
        xsql_put(g, ")");
        return;
    case XT_REF: {
        if (g->lx.cur.sheet[0]) {
            xsql_fail(g, "cross-sheet reference %s: lower the other sheet to a table first",
                      g->lx.cur.text);
            return;
        }
        char first[128];
        snprintf(first, sizeof first, "%s", g->lx.cur.text);
        XlsxLex save = g->lx;
        xlsx_lex_next(&g->lx);
        if (g->lx.cur.kind == XT_COLON) {
            xlsx_lex_next(&g->lx);
            if (xlsx_range_endpoint(&g->lx.cur)) {
                /* A range reached here is NOT a function argument -- those are
                 * expanded by the argument collector, which can turn one range
                 * into several arguments. A bare range in an expression has no
                 * row-expression meaning. */
                long c1, r1, c2, r2;
                if (!xlsx_parse_ref(first, &c1, &r1) ||
                    !xlsx_parse_ref(g->lx.cur.text, &c2, &r2) || r1 != r2) {
                    xsql_fail(g, "%s spans rows: that is an AGGREGATE and changes cardinality, so it is refused rather than lowered as a row-wise expression", first);
                    return;
                }
                xsql_fail(g, "%s: a range outside a function has no row-expression meaning", first);
                return;
            }
        }
        g->lx = save;
        xsql_ref(g, first);
        xlsx_lex_next(&g->lx);
        return;
    }
    case XT_NAME: {
        char nm[128];
        size_t i = 0;
        const char *raw = xlsx_strip_future_prefix(g->lx.cur.text);
        for (; raw[i] && i < sizeof nm - 1; i++) nm[i] = (char)toupper((unsigned char)raw[i]);
        nm[i] = '\0';
        if (strcmp(nm, "TRUE") == 0) { xsql_put(g, "1"); xlsx_lex_next(&g->lx); return; }
        if (strcmp(nm, "FALSE") == 0) { xsql_put(g, "0"); xlsx_lex_next(&g->lx); return; }
        if (xlsx_is_volatile(nm)) {
            xsql_fail(g, "%s is volatile and has no set-based meaning", nm);
            return;
        }
        /* A NAME not followed by '(' is a DEFINED NAME, not a call. Detected
         * before the argument collector runs, which would otherwise consume
         * the following tokens as if they were a parameter list and produce a
         * diagnostic naming the wrong thing. */
        {
            XlsxLex peek = g->lx;
            xlsx_lex_next(&peek);
            if (peek.cur.kind != XT_LPAREN) {
                xsql_fail(g, "%s is a defined name; the compiler has no value for it", nm);
                return;
            }
        }
        /* The Phase 2 family, refused BY NAME with what each would become, so
         * the diagnostic tells the reader where the work is rather than
         * complaining about a token inside the arguments. */
        if (strcmp(nm, "VLOOKUP") == 0 || strcmp(nm, "HLOOKUP") == 0 ||
            strcmp(nm, "XLOOKUP") == 0 || strcmp(nm, "INDEX") == 0 ||
            strcmp(nm, "MATCH") == 0 || strcmp(nm, "XMATCH") == 0) {
            xsql_fail(g, "%s lowers to a JOIN, which this phase does not do", nm);
            return;
        }
        if (strcmp(nm, "SUMIF") == 0 || strcmp(nm, "SUMIFS") == 0 ||
            strcmp(nm, "COUNTIF") == 0 || strcmp(nm, "COUNTIFS") == 0 ||
            strcmp(nm, "AVERAGEIF") == 0 || strcmp(nm, "AVERAGEIFS") == 0 ||
            strcmp(nm, "MAXIFS") == 0 || strcmp(nm, "MINIFS") == 0 ||
            strcmp(nm, "SUBTOTAL") == 0 || strcmp(nm, "AGGREGATE") == 0) {
            xsql_fail(g, "%s lowers to a filtered AGGREGATE, which changes cardinality and is not a row expression", nm);
            return;
        }
        /* Collect the argument list, each argument compiled in turn. */
        xlsx_lex_next(&g->lx);              /* on '(' */
        xlsx_lex_next(&g->lx);              /* past it */
        char *args[16];
        size_t argn = 0;
        size_t saved_len = g->len;
        if (g->lx.cur.kind != XT_RPAREN) {
            for (;;) {
                /* A ROW RANGE argument (B2:D2) becomes SEVERAL arguments, one
                 * per column. Expanded HERE rather than in the expression
                 * parser because only the collector can turn one argument into
                 * many -- emitting "b, c, d" as a single argument made
                 * SUM(B2:D2) compile to COALESCE(b, c, d, 0), which is SQL's
                 * first-non-null and not a sum at all. A plausible wrong
                 * number, caught by the oracle tier. */
                if (g->lx.cur.kind == XT_REF && !g->lx.cur.sheet[0]) {
                    char f1[128];
                    snprintf(f1, sizeof f1, "%s", g->lx.cur.text);
                    XlsxLex save2 = g->lx;
                    xlsx_lex_next(&g->lx);
                    if (g->lx.cur.kind == XT_COLON) {
                        xlsx_lex_next(&g->lx);
                        if (xlsx_range_endpoint(&g->lx.cur)) {
                            long c1, r1, c2, r2;
                            if (!xlsx_parse_ref(f1, &c1, &r1) ||
                                !xlsx_parse_ref(g->lx.cur.text, &c2, &r2)) {
                                xsql_fail(g, "%s: a whole-column range is an aggregate, not a row expression", f1);
                                for (size_t k = 0; k < argn; k++) free(args[k]);
                                return;
                            }
                            if (r1 != r2) {
                                xsql_fail(g, "%s spans rows: that is an AGGREGATE and changes cardinality, so it is refused rather than lowered as a row-wise expression", f1);
                                for (size_t k = 0; k < argn; k++) free(args[k]);
                                return;
                            }
                            if (c1 > c2) { long t = c1; c1 = c2; c2 = t; }
                            for (long c = c1; c <= c2 && argn < 16; c++) {
                                char letter[8];
                                size_t li = 0;
                                long cc = c + 1;
                                while (cc > 0 && li < sizeof letter - 1) {
                                    letter[li++] = (char)('A' + (cc - 1) % 26);
                                    cc = (cc - 1) / 26;
                                }
                                letter[li] = '\0';
                                for (size_t i2 = 0; i2 < li / 2; i2++) {
                                    char t = letter[i2]; letter[i2] = letter[li-1-i2]; letter[li-1-i2] = t;
                                }
                                char rf[32];
                                snprintf(rf, sizeof rf, "%s%ld", letter, r1);
                                size_t st = g->len;
                                xsql_ref(g, rf);
                                if (g->failed) { for (size_t k = 0; k < argn; k++) free(args[k]); return; }
                                size_t n2 = g->len - st;
                                args[argn] = malloc(n2 + 1);
                                if (!args[argn]) abort();
                                memcpy(args[argn], g->out + st, n2);
                                args[argn][n2] = '\0';
                                argn++;
                                g->len = st;
                                g->out[g->len] = '\0';
                            }
                            xlsx_lex_next(&g->lx);
                            if (g->lx.cur.kind != XT_COMMA) break;
                            xlsx_lex_next(&g->lx);
                            continue;
                        }
                    }
                    g->lx = save2;
                }
                size_t start = g->len;
                xsql_expr(g);
                if (g->failed) { for (size_t k = 0; k < argn; k++) free(args[k]); return; }
                size_t n = g->len - start;
                if (argn < 16) {
                    args[argn] = malloc(n + 1);
                    if (!args[argn]) abort();
                    memcpy(args[argn], g->out + start, n);
                    args[argn][n] = '\0';
                    argn++;
                }
                g->len = start;
                g->out[g->len] = '\0';
                if (g->lx.cur.kind != XT_COMMA) break;
                xlsx_lex_next(&g->lx);
            }
        }
        if (g->lx.cur.kind == XT_RPAREN) xlsx_lex_next(&g->lx);
        g->len = saved_len;
        g->out[g->len] = '\0';

        #define XSQL_DONE(...) do { for (size_t k = 0; k < argn; k++) free(args[k]); return; } while (0)
        if (strcmp(nm, "IF") == 0 && argn >= 2) {
            xsql_put(g, "CASE WHEN "); xsql_put(g, args[0]);
            xsql_put(g, " THEN "); xsql_put(g, args[1]);
            xsql_put(g, " ELSE "); xsql_put(g, argn >= 3 ? args[2] : "0");
            xsql_put(g, " END");
            XSQL_DONE();
        }
        if ((strcmp(nm, "AND") == 0 || strcmp(nm, "OR") == 0) && argn >= 1) {
            const char *joiner = strcmp(nm, "AND") == 0 ? " AND " : " OR ";
            xsql_put(g, "(");
            for (size_t k = 0; k < argn; k++) {
                if (k) xsql_put(g, joiner);
                xsql_put(g, "("); xsql_put(g, args[k]); xsql_put(g, ")");
            }
            xsql_put(g, ")");
            XSQL_DONE();
        }
        if (strcmp(nm, "NOT") == 0 && argn == 1) {
            xsql_put(g, "(NOT ("); xsql_put(g, args[0]); xsql_put(g, "))");
            XSQL_DONE();
        }
        if (strcmp(nm, "SUM") == 0 && argn >= 1) {
            /* Row-wise: the arguments are this row's columns. A column range
             * never reaches here -- it is refused above. */
            xsql_put(g, "(");
            for (size_t k = 0; k < argn; k++) {
                if (k) xsql_put(g, " + ");
                xsql_put(g, "COALESCE("); xsql_put(g, args[k]); xsql_put(g, ", 0)");
            }
            xsql_put(g, ")");
            XSQL_DONE();
        }
        if ((strcmp(nm, "MIN") == 0 || strcmp(nm, "MAX") == 0) && argn >= 1) {
            /* SQLite's scalar MIN/MAX take several arguments; the aggregate
             * form takes one, so a single argument would change meaning. */
            if (argn < 2) {
                xsql_fail(g, "%s with one argument is an aggregate in SQL, not a row expression", nm);
                XSQL_DONE();
            }
            xsql_put(g, strcmp(nm, "MIN") == 0 ? "MIN(" : "MAX(");
            for (size_t k = 0; k < argn; k++) {
                if (k) xsql_put(g, ", ");
                xsql_put(g, args[k]);
            }
            xsql_put(g, ")");
            XSQL_DONE();
        }
        if (strcmp(nm, "ROUND") == 0 && argn >= 1) {
            xsql_put(g, "ROUND("); xsql_put(g, args[0]);
            xsql_put(g, ", "); xsql_put(g, argn >= 2 ? args[1] : "0");
            xsql_put(g, ")");
            XSQL_DONE();
        }
        if (strcmp(nm, "ABS") == 0 && argn == 1) {
            xsql_put(g, "ABS("); xsql_put(g, args[0]); xsql_put(g, ")");
            XSQL_DONE();
        }
        if (strcmp(nm, "IFERROR") == 0 && argn == 2) {
            /* The only error SQL can produce here is NULL from a division by
             * zero, which is precisely what COALESCE catches. */
            xsql_put(g, "COALESCE("); xsql_put(g, args[0]);
            xsql_put(g, ", "); xsql_put(g, args[1]); xsql_put(g, ")");
            XSQL_DONE();
        }
        if (strcmp(nm, "CONCATENATE") == 0 || strcmp(nm, "CONCAT") == 0) {
            xsql_put(g, "(");
            for (size_t k = 0; k < argn; k++) {
                if (k) xsql_put(g, " || ");
                xsql_put(g, args[k]);
            }
            xsql_put(g, ")");
            XSQL_DONE();
        }
        if (strcmp(nm, "LEN") == 0 && argn == 1) {
            xsql_put(g, "LENGTH("); xsql_put(g, args[0]); xsql_put(g, ")");
            XSQL_DONE();
        }
        if (strcmp(nm, "UPPER") == 0 || strcmp(nm, "LOWER") == 0) {
            xsql_put(g, strcmp(nm, "UPPER") == 0 ? "UPPER(" : "LOWER(");
            xsql_put(g, argn ? args[0] : "''");
            xsql_put(g, ")");
            XSQL_DONE();
        }
        xsql_fail(g, "%s does not lower to a row expression in this phase", nm);
        XSQL_DONE();
        #undef XSQL_DONE
    }
    case XT_ERRLIT:
        xsql_fail(g, "%s: an error literal has no SQL equivalent", g->lx.cur.text);
        return;
    default:
        xsql_fail(g, "%s", "unexpected token");
        return;
    }
}

static void xsql_unary(XlsxSql *g) {
    if (g->lx.cur.kind == XT_OP && strcmp(g->lx.cur.text, "-") == 0) {
        xsql_put(g, "-");
        xlsx_lex_next(&g->lx);
        xsql_unary(g);
        return;
    }
    if (g->lx.cur.kind == XT_OP && strcmp(g->lx.cur.text, "+") == 0) {
        xlsx_lex_next(&g->lx);
        xsql_unary(g);
        return;
    }
    xsql_primary(g);
    /* Postfix percent, as in the evaluator. */
    while (g->lx.cur.kind == XT_OP && strcmp(g->lx.cur.text, "%") == 0) {
        xsql_put(g, " / 100.0");
        xlsx_lex_next(&g->lx);
    }
}

static void xsql_power(XlsxSql *g) {
    xsql_unary(g);
    while (!g->failed && g->lx.cur.kind == XT_OP && strcmp(g->lx.cur.text, "^") == 0) {
        /* SQLite has no ^ operator; POWER is the portable spelling and needs
         * the left side wrapped, which is why this is not a simple infix. */
        size_t start = 0;
        (void)start;
        char *lhs = copy_string(g->out);
        g->len = 0; g->out[0] = '\0';
        xsql_put(g, "POWER("); xsql_put(g, lhs); xsql_put(g, ", ");
        free(lhs);
        xlsx_lex_next(&g->lx);
        xsql_unary(g);
        xsql_put(g, ")");
    }
}

static void xsql_term(XlsxSql *g) {
    xsql_power(g);
    while (!g->failed && g->lx.cur.kind == XT_OP &&
           (strcmp(g->lx.cur.text, "*") == 0 || strcmp(g->lx.cur.text, "/") == 0)) {
        xsql_put(g, g->lx.cur.text[0] == '*' ? " * " : " / ");
        /* Excel's / by zero is an ERROR; SQLite's is NULL. Both propagate and
         * both are caught by IFERROR -> COALESCE, so the shapes agree; a
         * bare division by zero simply reads as NULL rather than #DIV/0!, and
         * that difference is documented rather than papered over. */
        xlsx_lex_next(&g->lx);
        xsql_power(g);
    }
}

static void xsql_arith(XlsxSql *g) {
    xsql_term(g);
    while (!g->failed && g->lx.cur.kind == XT_OP &&
           (strcmp(g->lx.cur.text, "+") == 0 || strcmp(g->lx.cur.text, "-") == 0)) {
        xsql_put(g, g->lx.cur.text[0] == '+' ? " + " : " - ");
        xlsx_lex_next(&g->lx);
        xsql_term(g);
    }
}

static void xsql_concat_level(XlsxSql *g) {
    xsql_arith(g);
    while (!g->failed && g->lx.cur.kind == XT_OP && strcmp(g->lx.cur.text, "&") == 0) {
        xsql_put(g, " || ");
        xlsx_lex_next(&g->lx);
        xsql_arith(g);
    }
}

static void xsql_expr(XlsxSql *g) {
    xsql_concat_level(g);
    while (!g->failed && g->lx.cur.kind == XT_OP &&
           (strcmp(g->lx.cur.text, "=") == 0 || strcmp(g->lx.cur.text, "<>") == 0 ||
            strcmp(g->lx.cur.text, "<") == 0 || strcmp(g->lx.cur.text, ">") == 0 ||
            strcmp(g->lx.cur.text, "<=") == 0 || strcmp(g->lx.cur.text, ">=") == 0)) {
        const char *op = g->lx.cur.text;
        xsql_put(g, strcmp(op, "=") == 0 ? " = " :
                    strcmp(op, "<>") == 0 ? " <> " :
                    strcmp(op, "<=") == 0 ? " <= " :
                    strcmp(op, ">=") == 0 ? " >= " :
                    strcmp(op, "<") == 0 ? " < " : " > ");
        xlsx_lex_next(&g->lx);
        xsql_concat_level(g);
    }
}

/* Evaluate one formula's TEXT (without the leading '='). */
static XlsxVal xlsx_eval_formula_in(XlsxWorkbook *wb, const XlsxSnap *snap,
                                 const char *sheet_name, XlsxSheetPool *pool,
                                 const char *formula, long cur_row, long cur_col,
                                 int *unsupported,
                                 char *unsupported_name, size_t un_len) {
    XlsxEval ev;
    memset(&ev, 0, sizeof ev);
    ev.wb = wb;
    ev.snap = snap;
    ev.sheet_name = sheet_name;
    ev.pool = pool;
    ev.cur_row = cur_row;
    ev.cur_col = cur_col;
    ev.lx.p = formula;
    ev.lx.bad = 0;
    ev.lx.names_wb = wb;
    ev.lx.names_sheet = xlsx_sheet_index(wb, sheet_name);
    xlsx_lex_next(&ev.lx);
    XlsxVal v = xlsx_expr(&ev);
    /* A formula that yields an EMPTY cell is ZERO, not empty. `=Z50` where Z50
     * is blank displays 0 in Excel, and the cached value in the file is 0.
     * Empty already coerces to 0 inside arithmetic (xlsx_as_num), so this is
     * only about the top-level result -- but it is not a rounding error:
     * measured over the corpus it accounts for 351,897 disagreeing cells,
     * about 6% of all disagreements, for this one line.
     *
     * It applies only to a formula RESULT. An empty string produced on purpose
     * -- IF(A1="","",...) -- is XV_STR and untouched, and a cell that does not
     * exist at all is still reported as unknown by xlsx.evaluate. */
    if (v.kind == XV_EMPTY) { xv_free(v); v = xv_num(0); }
    if (unsupported) *unsupported = ev.unsupported;
    if (unsupported_name && un_len) snprintf(unsupported_name, un_len, "%s", ev.unsupported_name);
    return v;
}

/* ------------------------------------------------------- the dependency graph
 *
 * Needed the moment something CHANGES. Until then every input carries Excel's
 * cached value and each formula is evaluable in isolation, which is what let
 * the evaluator be validated before this existed.
 *
 * Order matters and cannot be faked by iterating cells in sheet order: a
 * formula in row 2 may depend on one in row 40, so evaluating top to bottom
 * would feed it a stale input and produce a confidently wrong number. */

/* Every cell a formula reads, ranges expanded. Reuses the formula lexer so the
 * set of things treated as a reference cannot drift from what evaluation
 * treats as one. */
/* A dependency edge's TARGET, as written: a sheet (empty = the formula's own)
 * and a rectangle. Kept as a rectangle rather than expanded to cells because a
 * whole-column reference covers a million of them, and the graph only needs to
 * know which formula cells fall inside. */
typedef struct {
    char sheet[128];
    int external;
    long r1, c1, r2, c2;
} XlsxRefRect;

/* Every reference a formula makes, sheet-qualified and unexpanded. The
 * workbook and sheet index feed the lexer's defined-name splice: a formula
 * reading `Dbl` where Dbl names $A$6 DEPENDS on A6, and a graph that cannot
 * see through the name hands it a stale value in the wrong order. */
static void xlsx_formula_rects(const XlsxWorkbook *wb, long sheet_idx,
                               const char *formula, XlsxRefRect **out, size_t *n) {
    size_t cap = 0;
    *out = NULL; *n = 0;
    XlsxLex lx;
    memset(&lx, 0, sizeof lx);
    lx.p = formula;
    lx.bad = 0;
    lx.names_wb = wb;
    lx.names_sheet = sheet_idx;
    xlsx_lex_next(&lx);
    while (lx.cur.kind != XT_END) {
        if (!xlsx_range_endpoint(&lx.cur)) { xlsx_lex_next(&lx); continue; }
        XlsxRefRect rect;
        memset(&rect, 0, sizeof rect);
        snprintf(rect.sheet, sizeof rect.sheet, "%s", lx.cur.sheet);
        rect.external = lx.cur.external;
        char first[128];
        snprintf(first, sizeof first, "%s", lx.cur.text);
        XlsxLex save = lx;
        xlsx_lex_next(&lx);
        char second[128] = "";
        int is_range = 0;
        if (lx.cur.kind == XT_COLON) {
            xlsx_lex_next(&lx);
            if (xlsx_range_endpoint(&lx.cur)) {
                snprintf(second, sizeof second, "%s", lx.cur.text);
                is_range = 1;
                xlsx_lex_next(&lx);
            } else {
                lx = save;
                xlsx_lex_next(&lx);
            }
        }
        long c1, r1, c2, r2;
        if (!is_range) {
            if (!xlsx_parse_ref(first, &c1, &r1)) continue;
            c2 = c1; r2 = r1;
        } else {
            /* Bounds without a snapshot: an open end becomes the sheet's
             * maximum, and membership testing clips it to reality. */
            if (!xlsx_parse_ref(first, &c1, &r1)) {
                int letters = 1;
                for (const char *p = first; *p; p++) if (!isalpha((unsigned char)*p)) letters = 0;
                if (letters) {
                    c1 = 0; for (const char *p = first; *p; p++) c1 = c1 * 26 + (toupper((unsigned char)*p) - 'A' + 1);
                    c1 -= 1; r1 = 1;
                } else { c1 = 0; r1 = strtol(first, NULL, 10); }
            }
            if (!xlsx_parse_ref(second, &c2, &r2)) {
                int letters = 1;
                for (const char *p = second; *p; p++) if (!isalpha((unsigned char)*p)) letters = 0;
                if (letters) {
                    c2 = 0; for (const char *p = second; *p; p++) c2 = c2 * 26 + (toupper((unsigned char)*p) - 'A' + 1);
                    c2 -= 1; r2 = 1048576;
                } else { c2 = 16383; r2 = strtol(second, NULL, 10); }
            }
        }
        if (c1 > c2) { long t = c1; c1 = c2; c2 = t; }
        if (r1 > r2) { long t = r1; r1 = r2; r2 = t; }
        rect.r1 = r1; rect.c1 = c1; rect.r2 = r2; rect.c2 = c2;
        if (*n == cap) {
            cap = cap ? cap * 2 : 8;
            XlsxRefRect *g = realloc(*out, cap * sizeof *g);
            if (!g) abort();
            *out = g;
        }
        (*out)[(*n)++] = rect;
    }
}

static void xlsx_formula_refs(const XlsxWorkbook *wb, long sheet_idx,
                              const char *formula, long **rows, long **cols, size_t *n) {
    size_t cap = 0;
    *rows = NULL; *cols = NULL; *n = 0;
    XlsxLex lx;
    memset(&lx, 0, sizeof lx);   /* the splice stack must start empty */
    lx.p = formula;
    lx.bad = 0;
    lx.names_wb = wb;
    lx.names_sheet = sheet_idx;
    xlsx_lex_next(&lx);
    while (lx.cur.kind != XT_END) {
        if (lx.cur.kind != XT_REF) {
            xlsx_lex_next(&lx);
            continue;
        }
        char first[128];
        snprintf(first, sizeof first, "%s", lx.cur.text);
        long c1, r1, c2, r2;
        if (!xlsx_parse_ref(first, &c1, &r1)) { xlsx_lex_next(&lx); continue; }
        c2 = c1; r2 = r1;
        XlsxLex save = lx;
        xlsx_lex_next(&lx);
        if (lx.cur.kind == XT_COLON) {
            xlsx_lex_next(&lx);
            if (lx.cur.kind == XT_REF && xlsx_parse_ref(lx.cur.text, &c2, &r2)) {
                xlsx_lex_next(&lx);
            } else {
                lx = save;
                xlsx_lex_next(&lx);
                c2 = c1; r2 = r1;
            }
        }
        if (c1 > c2) { long t = c1; c1 = c2; c2 = t; }
        if (r1 > r2) { long t = r1; r1 = r2; r2 = t; }
        for (long r = r1; r <= r2; r++) {
            for (long c = c1; c <= c2; c++) {
                if (*n == cap) {
                    cap = cap ? cap * 2 : 8;
                    long *gr = realloc(*rows, cap * sizeof(long));
                    long *gc = realloc(*cols, cap * sizeof(long));
                    if (!gr || !gc) abort();
                    *rows = gr; *cols = gc;
                }
                (*rows)[*n] = r;
                (*cols)[*n] = c;
                (*n)++;
            }
        }
    }
}

/* Persist recalculated values into a sheet's part. Only the <v> of formula
 * cells is touched: the formula itself, every other cell and every other part
 * are left exactly as they were, which is what keeps round-trip fidelity. */
static void xlsx_writeback_sheet(XlsxWorkbook *wb, const char *sheet_name,
                                 const XlsxSnap *snap) {
    XlsxSheet *sheet = xlsx_find_sheet(wb, sheet_name);
    XlsxPart *sp = sheet && sheet->part ? xlsx_find_part(wb, sheet->part) : NULL;
    xmlDocPtr doc = sp ? xlsx_parse_part(sp) : NULL;
    if (!doc) return;
    xmlNodePtr root = xmlDocGetRootElement(doc);
    for (xmlNodePtr n = root ? root->children : NULL; n; n = n->next) {
        if (!xlsx_is(n, "sheetData")) continue;
        for (xmlNodePtr r = n->children; r; r = r->next) {
            if (!xlsx_is(r, "row")) continue;
            for (xmlNodePtr c = r->children; c; c = c->next) {
                if (!xlsx_is(c, "c")) continue;
                char *ref = xlsx_prop(c, "r");
                long col = 0, row = 0;
                if (!ref || !xlsx_parse_ref(ref, &col, &row)) { free(ref); continue; }
                free(ref);
                const XlsxSnapCell *sc = xlsx_snap_at(snap, row, col);
                if (!sc || !sc->formula) continue;
                char buf[64];
                const char *newtype = NULL;
                const char *text = buf;
                switch (sc->kind) {
                case XV_NUM: snprintf(buf, sizeof buf, "%.15g", sc->num); break;
                case XV_BOOL: snprintf(buf, sizeof buf, "%s", sc->num ? "1" : "0"); newtype = "b"; break;
                case XV_STR: text = sc->str ? sc->str : ""; newtype = "str"; break;
                case XV_ERR: text = sc->str ? sc->str : "#ERROR"; newtype = "e"; break;
                default: snprintf(buf, sizeof buf, "0"); break;
                }
                if (newtype) xmlSetProp(c, (const xmlChar *)"t", (const xmlChar *)newtype);
                else xmlUnsetProp(c, (const xmlChar *)"t");
                xmlNodePtr v = NULL;
                for (xmlNodePtr k = c->children; k; k = k->next) {
                    if (xlsx_is(k, "v")) { v = k; break; }
                }
                if (!v) v = xmlNewChild(c, NULL, (const xmlChar *)"v", NULL);
                xmlNodeSetContent(v, (const xmlChar *)text);
            }
        }
    }
    xmlChar *dumped = NULL;
    int dumped_len = 0;
    xmlDocDumpMemory(doc, &dumped, &dumped_len);
    xmlFreeDoc(doc);
    if (dumped) {
        xlsx_part_replace(sp, (const char *)dumped, (size_t)dumped_len);
        xmlFree(dumped);
    }
}

/* ====================================================== WORKBOOK-WIDE RECALC
 *
 * xlsx.recalc(wb, sheet) orders one sheet. That was correct while the evaluator
 * could not see another sheet at all, but once cross-sheet references worked it
 * became a trap: recalculating sheet A after changing sheet B used B's STALE
 * cached values and produced a confident wrong number, which is the failure
 * this module is built to avoid. xlsx.recalc(wb) closes it.
 *
 * A node is one cell of one sheet, addressed as base[sheet] + position. The
 * graph spans sheets, so the topological order does too -- and a cycle can now
 * run A!x -> B!y -> A!x, which is reported rather than iterated.
 *
 * The walk is an EXPLICIT STACK, not recursion. Depth here is the length of a
 * dependency chain, which on a real workbook can be tens of thousands of cells
 * long; recursing would overflow the stack exactly as the JSON parser once did
 * (PLAT-JSON). */
typedef struct {
    XlsxSnap **snaps;      /* one per sheet, borrowed from the pool */
    char **names;
    size_t *base;          /* node index of each sheet's first cell */
    size_t sheet_count;
    size_t node_count;
} XlsxBook;

/* Which sheet is this reference to? Empty means the formula's own sheet. */
static long xlsx_book_sheet(const XlsxBook *bk, const char *name, long self) {
    if (!name || !*name) return self;
    for (size_t i = 0; i < bk->sheet_count; i++)
        if (strcmp(bk->names[i], name) == 0) return (long)i;
    return -1;
}

/* Append every FORMULA cell inside `rect` on sheet `si` to `deps`.
 *
 * Two strategies, because a reference may be a single cell or a whole column.
 * Below the threshold each coordinate is looked up directly; above it the
 * sheet's own cells are scanned once and tested for membership. Enumerating
 * A:B literally would mean a million lookups per reference. */
static void xlsx_book_deps(const XlsxBook *bk, long si, const XlsxRefRect *rect,
                           size_t **deps, size_t *dn, size_t *dcap) {
    if (si < 0 || (size_t)si >= bk->sheet_count) return;
    const XlsxSnap *s = bk->snaps[si];
    if (!s) return;
    double area = (double)(rect->r2 - rect->r1 + 1) * (double)(rect->c2 - rect->c1 + 1);
    size_t added_from = *dn;
    (void)added_from;
    if (area <= 4096.0) {
        for (long r = rect->r1; r <= rect->r2; r++) {
            for (long c = rect->c1; c <= rect->c2; c++) {
                size_t p = xlsx_snap_pos(s, r, c);
                if (p == (size_t)-1 || !s->cells[p].formula) continue;
                if (*dn == *dcap) {
                    *dcap = *dcap ? *dcap * 2 : 16;
                    size_t *g = realloc(*deps, *dcap * sizeof *g);
                    if (!g) abort();
                    *deps = g;
                }
                (*deps)[(*dn)++] = bk->base[si] + p;
            }
        }
        return;
    }
    for (size_t p = 0; p < s->count; p++) {
        const XlsxSnapCell *sc = &s->cells[p];
        if (!sc->formula) continue;
        if (sc->row < rect->r1 || sc->row > rect->r2) continue;
        if (sc->col < rect->c1 || sc->col > rect->c2) continue;
        if (*dn == *dcap) {
            *dcap = *dcap ? *dcap * 2 : 16;
            size_t *g = realloc(*deps, *dcap * sizeof *g);
            if (!g) abort();
            *deps = g;
        }
        (*deps)[(*dn)++] = bk->base[si] + p;
    }
}

/* Depth-first topological order over the formula cells. `state` is 0 unvisited,
 * 1 in-progress, 2 done; an edge back into an in-progress cell is a CIRCULAR
 * REFERENCE, which is reported rather than iterated toward a fixed point (Excel
 * only does that when the user opts in). */
static void xlsx_topo_visit(const XlsxWorkbook *wb, long sheet_idx,
                            const XlsxSnap *snap, size_t i, int *state,
                            size_t *order, size_t *on, int *circular) {
    if (state[i] == 2) return;
    if (state[i] == 1) { circular[i] = 1; return; }
    state[i] = 1;
    const XlsxSnapCell *c = &snap->cells[i];
    if (c->formula) {
        long *rr = NULL, *cc = NULL;
        size_t rn = 0;
        xlsx_formula_refs(wb, sheet_idx, c->formula, &rr, &cc, &rn);
        for (size_t k = 0; k < rn; k++) {
            /* Indexed, not scanned. This loop is per-reference inside a
             * per-formula walk, so a linear scan here made building the
             * dependency graph quadratic in the sheet -- the same defect as in
             * xlsx_snap_at, and on the same workbooks. */
            size_t j = xlsx_snap_pos(snap, rr[k], cc[k]);
            if (j != (size_t)-1 && snap->cells[j].formula) {
                xlsx_topo_visit(wb, sheet_idx, snap, j, state, order, on, circular);
                if (circular[j]) circular[i] = 1;
            }
        }
        free(rr); free(cc);
    }
    state[i] = 2;
    order[(*on)++] = i;
}

static Value xlsx_val_to_gbasic(XlsxVal v) {
    switch (v.kind) {
    case XV_NUM:  return xlsx_num(v.num);
    case XV_BOOL: return value_bool((int)v.num);
    case XV_STR:  return value_string(v.str ? v.str : "");
    case XV_ERR:  return value_string(v.str ? v.str : "#ERROR");
    default:      return value_unknown();
    }
}

/* ----------------------------------------------------------- the value kind */

static Value value_workbook(XlsxWorkbook *wb) {
    Value value = {0};
    value.kind = VALUE_WORKBOOK;
    value.as.workbook = wb;
    return value;
}

#endif /* HAVE_ZLIB && HAVE_LIBXML2 -- opened before the READER, above.
         * Everything from there to here needs libxml2 and zlib types. What
         * follows must exist in BOTH configurations: the workbook refcount
         * helpers, and xlsx_eval_call, which is what returns the clean
         * runtime error when the feature is compiled out. */
static void xlsx_workbook_retain(XlsxWorkbook *wb) {
    if (wb) {
        wb->ref_count++;
    }
}

static void xlsx_workbook_release(XlsxWorkbook *wb) {
    if (!wb) {
        return;
    }
    if (--wb->ref_count > 0) {
        return;
    }
#if HAVE_ZLIB && HAVE_LIBXML2
    xlsx_parts_free(wb->parts, wb->part_count);
#endif
    for (size_t i = 0; i < wb->sheet_count; i++) {
        free(wb->sheets[i].name);
        free(wb->sheets[i].part);
        free(wb->sheets[i].rel_id);
    }
    free(wb->sheets);
    for (size_t i = 0; i < wb->shared_count; i++) {
        free(wb->shared[i]);
    }
    free(wb->shared);
    for (size_t i = 0; i < wb->defined_count; i++) {
        free(wb->defined[i].name);
        free(wb->defined[i].refers);
    }
    free(wb->defined);
    free(wb->xf_fmt);
    for (size_t i = 0; i < wb->fmt_count; i++) {
        free(wb->fmt_codes[i]);
    }
    free(wb->fmt_codes);
    free(wb->fmt_ids);
    free(wb->path);
    free(wb);
}

/* ------------------------------------------------------------ the gBASIC API */

#if HAVE_ZLIB && HAVE_LIBXML2
/* ====================================================== CREATING (gap G14)
 *
 * The engine edited workbooks and could not make one (gap G14 from the gBASIC
 * books, whose simulated warehouse had to be a Python script). A new workbook
 * is the smallest set of parts Excel and LibreOffice open: content types, the
 * package and workbook relationships, the workbook, a styles part (cell style
 * 0, General) and one empty sheet. A sheet is added by appending to those
 * parts' text, and a cell is placed in its row, in column order, the row
 * inserted in row order when absent. Typed values become what a spreadsheet
 * holds: a serial and a number format (G13 read backwards), so a date written
 * reads back as the date. */

static void xlsx_add_part(XlsxWorkbook *wb, const char *name, const char *text) {
    XlsxPart *g = realloc(wb->parts, (wb->part_count + 1) * sizeof *g);
    if (!g) abort();
    wb->parts = g;
    XlsxPart *p = &wb->parts[wb->part_count++];
    memset(p, 0, sizeof *p);
    p->name = copy_string(name);
    p->length = strlen(text);
    p->data = malloc(p->length ? p->length : 1);
    if (!p->data) abort();
    memcpy(p->data, text, p->length);
    p->modelled = 1;
}

/* Insert `text` before the last occurrence of `tag` in a part's bytes. 0 when
 * the tag is not there. */
static int xlsx_part_insert_before(XlsxPart *p, const char *tag, const char *text) {
    size_t tn = strlen(tag), xn = strlen(text);
    if (!p || p->length < tn) return 0;
    size_t at = (size_t)-1;
    for (size_t i = p->length - tn + 1; i-- > 0;) {
        if (memcmp(p->data + i, tag, tn) == 0) { at = i; break; }
    }
    if (at == (size_t)-1) return 0;
    unsigned char *d = malloc(p->length + xn);
    if (!d) abort();
    memcpy(d, p->data, at);
    memcpy(d + at, text, xn);
    memcpy(d + at + xn, p->data + at, p->length - at);
    free(p->data);
    p->data = d;
    p->length += xn;
    return 1;
}

static void xlsx_reload_sheets(XlsxWorkbook *wb) {
    for (size_t i = 0; i < wb->sheet_count; i++) {
        free(wb->sheets[i].name);
        free(wb->sheets[i].part);
        free(wb->sheets[i].rel_id);
    }
    free(wb->sheets);
    wb->sheets = NULL;
    wb->sheet_count = 0;
    /* the defined names are read with the sheets, and appended: kept, each
     * would be there twice, and a name changed since read the old way first */
    for (size_t i = 0; i < wb->defined_count; i++) {
        free(wb->defined[i].name);
        free(wb->defined[i].refers);
    }
    free(wb->defined);
    wb->defined = NULL;
    wb->defined_count = 0;
    xlsx_load_sheets(wb);
}

static void xlsx_styles_forget(XlsxWorkbook *wb) {
    free(wb->xf_fmt);
    wb->xf_fmt = NULL;
    wb->xf_count = 0;
    for (size_t i = 0; i < wb->fmt_count; i++) free(wb->fmt_codes[i]);
    free(wb->fmt_codes);
    free(wb->fmt_ids);
    wb->fmt_codes = NULL;
    wb->fmt_ids = NULL;
    wb->fmt_count = 0;
    wb->styles_loaded = 0;
}

static const char *XLSX_NS = "http://schemas.openxmlformats.org/spreadsheetml/2006/main";
static const char *XLSX_REL_NS = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
static const char *XLSX_WS_CT = "application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml";
static const char *XLSX_WS_REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet";

/* Excel's rules for a sheet name: 1 to 31 characters, none of []:*?/\, not
 * beginning or ending with an apostrophe, and unique ignoring case. */
static int xlsx_sheet_name_ok(XlsxWorkbook *wb, const char *name, char *why, size_t wn) {
    size_t n = strlen(name);
    /* the RAW count: `name` is often a plain buffer (xlsx.new copies its
       argument into one), and string_cp_count reads a runtime string's header
       before the data, which a plain buffer does not have. It read the stack
       there, and a valid name was refused once the stack under it changed
       (found 2026-11-08 by valgrind, when an unrelated change moved it). */
    if (n == 0 || string_codepoint_count(name, n) > 31) {
        snprintf(why, wn, "a sheet name is 1 to 31 characters");
        return 0;
    }
    if (strpbrk(name, "[]:*?/\\")) {
        snprintf(why, wn, "a sheet name cannot hold any of [ ] : * ? / \\");
        return 0;
    }
    if (name[0] == '\'' || name[n - 1] == '\'') {
        snprintf(why, wn, "a sheet name cannot begin or end with an apostrophe");
        return 0;
    }
    for (size_t i = 0; i < wb->sheet_count; i++) {
        if (strcasecmp(wb->sheets[i].name, name) == 0) {
            snprintf(why, wn, "there is already a sheet %s (names are compared without case)", wb->sheets[i].name);
            return 0;
        }
    }
    return 1;
}

static int xlsx_add_sheet(XlsxWorkbook *wb, const char *name, char *why, size_t wn) {
    if (!xlsx_sheet_name_ok(wb, name, why, wn)) return 0;
    XlsxPart *wbp = xlsx_find_part(wb, "xl/workbook.xml");
    XlsxPart *relp = xlsx_find_part(wb, "xl/_rels/workbook.xml.rels");
    XlsxPart *ctp = xlsx_find_part(wb, "[Content_Types].xml");
    if (!wbp || !relp || !ctp) {
        snprintf(why, wn, "the workbook has no workbook part, relationships or content types to add a sheet to");
        return 0;
    }
    /* a part, a relationship id and a sheet id nothing holds yet */
    char part[64], rel[32], text[1024];
    int k = 1;
    do {
        snprintf(part, sizeof part, "xl/worksheets/sheet%d.xml", k++);
    } while (xlsx_find_part(wb, part));
    long max_rid = 0, max_sid = 0;
    for (size_t i = 0; i + 7 < relp->length; i++) {
        if (memcmp(relp->data + i, "Id=\"rId", 7) == 0) {
            long v = strtol((const char *)relp->data + i + 7, NULL, 10);
            if (v > max_rid) max_rid = v;
        }
    }
    for (size_t i = 0; i + 9 < wbp->length; i++) {
        if (memcmp(wbp->data + i, "sheetId=\"", 9) == 0) {
            long v = strtol((const char *)wbp->data + i + 9, NULL, 10);
            if (v > max_sid) max_sid = v;
        }
    }
    snprintf(rel, sizeof rel, "rId%ld", max_rid + 1);
    /* the name is escaped for an attribute */
    char esc[400];
    size_t e = 0;
    for (const char *p = name; *p && e + 7 < sizeof esc; p++) {
        if (*p == '&') { memcpy(esc + e, "&amp;", 5); e += 5; }
        else if (*p == '"') { memcpy(esc + e, "&quot;", 6); e += 6; }
        else if (*p == '<') { memcpy(esc + e, "&lt;", 4); e += 4; }
        else if (*p == '>') { memcpy(esc + e, "&gt;", 4); e += 4; }
        else esc[e++] = *p;
    }
    esc[e] = '\0';
    snprintf(text, sizeof text, "<sheet name=\"%s\" sheetId=\"%ld\" r:id=\"%s\"/>", esc, max_sid + 1, rel);
    if (!xlsx_part_insert_before(wbp, "</sheets>", text)) {
        snprintf(why, wn, "the workbook part has no sheet list");
        return 0;
    }
    snprintf(text, sizeof text, "<Relationship Id=\"%s\" Type=\"%s\" Target=\"%s\"/>", rel, XLSX_WS_REL,
             part + 3);
    xlsx_part_insert_before(relp, "</Relationships>", text);
    snprintf(text, sizeof text, "<Override PartName=\"/%s\" ContentType=\"%s\"/>", part, XLSX_WS_CT);
    xlsx_part_insert_before(ctp, "</Types>", text);
    snprintf(text, sizeof text,
             "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<worksheet xmlns=\"%s\" "
             "xmlns:r=\"%s\"><sheetData/></worksheet>", XLSX_NS, XLSX_REL_NS);
    xlsx_add_part(wb, part, text);
    xlsx_reload_sheets(wb);
    return 1;
}

static XlsxWorkbook *xlsx_new_workbook(const char *first_sheet) {
    XlsxWorkbook *wb = calloc(1, sizeof *wb);
    if (!wb) abort();
    wb->ref_count = 1;
    char text[2048];
    snprintf(text, sizeof text,
             "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<Types xmlns=\"http://schemas."
             "openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/"
             "vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/"
             "xml\"/><Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-"
             "officedocument.spreadsheetml.sheet.main+xml\"/><Override PartName=\"/xl/styles.xml\" ContentType=\""
             "application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/></Types>");
    xlsx_add_part(wb, "[Content_Types].xml", text);
    xlsx_add_part(wb, "_rels/.rels",
                  "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<Relationships xmlns=\"http://"
                  "schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://"
                  "schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/"
                  "workbook.xml\"/></Relationships>");
    snprintf(text, sizeof text,
             "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<workbook xmlns=\"%s\" xmlns:r=\"%s\">"
             "<workbookPr/><sheets></sheets></workbook>", XLSX_NS, XLSX_REL_NS);
    xlsx_add_part(wb, "xl/workbook.xml", text);
    xlsx_add_part(wb, "xl/_rels/workbook.xml.rels",
                  "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<Relationships xmlns=\"http://"
                  "schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://"
                  "schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
                  "</Relationships>");
    snprintf(text, sizeof text,
             "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<styleSheet xmlns=\"%s\"><numFmts "
             "count=\"0\"/><fonts count=\"1\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts><fills "
             "count=\"2\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/>"
             "</fill></fills><borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
             "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
             "<cellXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/></cellXfs>"
             "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles></styleSheet>",
             XLSX_NS);
    xlsx_add_part(wb, "xl/styles.xml", text);
    xlsx_load_sheets(wb);
    char why[200];
    if (!xlsx_add_sheet(wb, first_sheet, why, sizeof why)) {
        xlsx_add_sheet(wb, "Sheet1", why, sizeof why);
    }
    return wb;
}

/* A node as text, for telling two styles' pieces apart: two fonts (or fills,
 * or cell styles) that read alike show alike. Attributes are in name order,
 * since their order is not content: a style made bold and then given a
 * format, and one given the format and then made bold, are one style. */
static int xlsx_attr_cmp(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void xlsx_canon(StringBuilder *sb, xmlNodePtr n) {
    for (; n; n = n->next) {
        if (n->type == XML_TEXT_NODE && n->content) {
            sb_append_text(sb, (const char *)n->content);
            continue;
        }
        if (n->type != XML_ELEMENT_NODE) continue;
        sb_append_text(sb, "<");
        sb_append_text(sb, (const char *)n->name);
        size_t k = 0;
        for (xmlAttrPtr a = n->properties; a; a = a->next) k++;
        char **attrs = calloc(k ? k : 1, sizeof *attrs);
        if (!attrs) abort();
        k = 0;
        for (xmlAttrPtr a = n->properties; a; a = a->next) {
            xmlChar *v = xmlNodeListGetString(n->doc, a->children, 1);
            size_t len = strlen((const char *)a->name) + (v ? strlen((const char *)v) : 0) + 2;
            attrs[k] = malloc(len);
            if (!attrs[k]) abort();
            snprintf(attrs[k], len, "%s=%s", (const char *)a->name, v ? (const char *)v : "");
            xmlFree(v);
            k++;
        }
        qsort(attrs, k, sizeof *attrs, xlsx_attr_cmp);
        for (size_t i = 0; i < k; i++) {
            sb_append_text(sb, " ");
            sb_append_text(sb, attrs[i]);
            free(attrs[i]);
        }
        free(attrs);
        sb_append_text(sb, ">");
        xlsx_canon(sb, n->children);
        sb_append_text(sb, "</>");
    }
}

static char *xlsx_node_dump(xmlDocPtr doc, xmlNodePtr n) {
    (void)doc;
    StringBuilder sb;
    sb_init(&sb);
    xmlNodePtr next = n->next;
    n->next = NULL;   /* the node alone, not its siblings */
    xlsx_canon(&sb, n);
    n->next = next;
    return sb_take(&sb);
}

/* A node copied out of the styles part names the default namespace itself
 * (libxml declares it on the copy, which has no parent to inherit from), and
 * would be written with a needless xmlns once put back. The copy and its
 * elements use the root's instead. */
static void xlsx_ns_remap(xmlNodePtr n, xmlNsPtr from, xmlNsPtr to) {
    for (; n; n = n->next) {
        if (n->type != XML_ELEMENT_NODE) continue;
        if (n->ns == from) n->ns = to;
        xlsx_ns_remap(n->children, from, to);
    }
}

static xmlNodePtr xlsx_copy_in(xmlDocPtr doc, xmlNodePtr root, xmlNodePtr src) {
    xmlNodePtr c = xmlDocCopyNode(src, doc, 1);
    if (!c) abort();
    for (xmlNsPtr *pp = &c->nsDef; *pp;) {
        xmlNsPtr d = *pp;
        if (!d->prefix && root->ns && d->href && xmlStrEqual(d->href, root->ns->href)) {
            *pp = d->next;
            c->ns = c->ns == d ? root->ns : c->ns;
            xlsx_ns_remap(c->children, d, root->ns);
            d->next = NULL;
            xmlFreeNs(d);
        } else {
            pp = &d->next;
        }
    }
    return c;
}

static xmlNodePtr xlsx_nth_child(xmlNodePtr parent, const char *name, long k) {
    for (xmlNodePtr c = parent ? parent->children : NULL; c; c = c->next) {
        if (xlsx_is(c, name) && k-- == 0) return c;
    }
    return NULL;
}

/* The index in `pool` (fonts, fills or cellXfs) of a child showing as `cand`
 * does, `prefer` first when it is one; else `cand` is added at the end and
 * the pool's count kept. `cand` is consumed. *added says which. */
static long xlsx_pool_index(xmlDocPtr doc, xmlNodePtr pool, const char *name, xmlNodePtr cand, long prefer,
                            int *added) {
    char *want = xlsx_node_dump(doc, cand);
    long i = 0, first = -1, hit = -1;
    for (xmlNodePtr c = pool->children; c; c = c->next) {
        if (!xlsx_is(c, name)) continue;
        char *got = xlsx_node_dump(doc, c);
        if (strcmp(got, want) == 0) {
            if (first < 0) first = i;
            if (i == prefer) hit = i;
        }
        free(got);
        i++;
    }
    free(want);
    if (hit < 0) hit = first;
    if (hit >= 0) {
        xmlFreeNode(cand);
        return hit;
    }
    xmlAddChild(pool, cand);
    char buf[32];
    snprintf(buf, sizeof buf, "%ld", i + 1);
    xmlSetProp(pool, (const xmlChar *)"count", (const xmlChar *)buf);
    *added = 1;
    return i;
}

static long xlsx_attr_long(xmlNodePtr n, const char *name) {
    char *v = xlsx_prop(n, name);
    long r = v ? strtol(v, NULL, 10) : 0;
    free(v);
    return r;
}

/* A cell style's applyX says it differs from the default in X: set when the
 * id it now names is not the default's 0, and taken off when it is, so a
 * fill taken off leaves the default style, not a twin of it. */
static void xlsx_apply_flag(xmlNodePtr xf, const char *flag, long id) {
    if (id) xmlSetProp(xf, (const xmlChar *)flag, (const xmlChar *)"1");
    else xmlUnsetProp(xf, (const xmlChar *)flag);
}

/* `node` into the styleSheet before the first of `later` it holds */
static void xlsx_styles_place(xmlNodePtr root, xmlNodePtr node, const char *const *later) {
    for (xmlNodePtr c = root->children; c; c = c->next) {
        for (int i = 0; later[i]; i++) {
            if (xlsx_is(c, later[i])) {
                xmlAddPrevSibling(c, node);
                return;
            }
        }
    }
    xmlAddChild(root, node);
}

/* The cell style a cell moves to when its style `base` is changed only as
 * asked (G55 from the gBASIC books): `code` a number format, or NULL to keep
 * base's; `bold` 1 or 0, or -1 to keep; `fill` six hex digits or "none", or
 * NULL to keep. Everything else of base's -- border, alignment, protection --
 * is kept, so setting a heading bold keeps its money format, and a money
 * format keeps its bold. A style that already shows the result is used
 * rather than another made. -1 with *why when the workbook's styles part
 * cannot hold it. */
static long xlsx_style_derive(XlsxWorkbook *wb, long base, const char *code, int bold, const char *fill,
                              char *why, size_t wn) {
    xlsx_load_styles(wb);
    XlsxPart *sp = xlsx_find_part(wb, "xl/styles.xml");
    if (!sp) {
        snprintf(why, wn, "the workbook has no styles part, so a cell's style cannot be changed");
        return -1;
    }
    xmlDocPtr doc = xlsx_parse_part(sp);
    xmlNodePtr root = doc ? xmlDocGetRootElement(doc) : NULL;
    if (!root) {
        if (doc) xmlFreeDoc(doc);
        snprintf(why, wn, "the styles part is not well-formed XML");
        return -1;
    }
    xmlNodePtr numfmts = NULL, fonts = NULL, fills = NULL, cellxfs = NULL;
    for (xmlNodePtr n = root->children; n; n = n->next) {
        if (xlsx_is(n, "numFmts")) numfmts = n;
        if (xlsx_is(n, "fonts")) fonts = n;
        if (xlsx_is(n, "fills")) fills = n;
        if (xlsx_is(n, "cellXfs")) cellxfs = n;
    }
    xmlNodePtr bx = cellxfs ? xlsx_nth_child(cellxfs, "xf", base) : NULL;
    if (!bx && cellxfs) bx = xlsx_nth_child(cellxfs, "xf", 0);
    if (!bx) {
        xmlFreeDoc(doc);
        snprintf(why, wn, "the styles part has no cell styles (cellXfs)");
        return -1;
    }
    int added = 0;
    /* A workbook may have no fonts or fills (both are optional, and a cell
     * style then names the reader's default). They are made, holding what
     * Excel reserves -- its default font; fills none and gray125 -- and put
     * where a styleSheet orders them, before what follows them. */
    const char *after_fonts[] = { "fills", "borders", "cellStyleXfs", "cellXfs", "cellStyles", "dxfs",
                                  "tableStyles", "colors", "extLst", NULL };
    if (bold >= 0 && !fonts) {
        fonts = xmlNewDocNode(doc, root->ns, (const xmlChar *)"fonts", NULL);
        xmlSetProp(fonts, (const xmlChar *)"count", (const xmlChar *)"1");
        xmlNodePtr f0 = xmlNewChild(fonts, root->ns, (const xmlChar *)"font", NULL);
        xmlSetProp(xmlNewChild(f0, root->ns, (const xmlChar *)"sz", NULL), (const xmlChar *)"val", (const xmlChar *)"11");
        xmlSetProp(xmlNewChild(f0, root->ns, (const xmlChar *)"name", NULL), (const xmlChar *)"val",
                   (const xmlChar *)"Calibri");
        xlsx_styles_place(root, fonts, after_fonts);
        added = 1;
    }
    if (fill && !fills) {
        fills = xmlNewDocNode(doc, root->ns, (const xmlChar *)"fills", NULL);
        xmlSetProp(fills, (const xmlChar *)"count", (const xmlChar *)"2");
        const char *kinds[] = { "none", "gray125" };
        for (int k = 0; k < 2; k++) {
            xmlNodePtr f = xmlNewChild(fills, root->ns, (const xmlChar *)"fill", NULL);
            xmlSetProp(xmlNewChild(f, root->ns, (const xmlChar *)"patternFill", NULL), (const xmlChar *)"patternType",
                       (const xmlChar *)kinds[k]);
        }
        xlsx_styles_place(root, fills, after_fonts + 1);
        added = 1;
    }
    char buf[32];
    xmlNodePtr cand = xlsx_copy_in(doc, root, bx);
    if (code) {
        /* Written as the workbook's OWN format, never a built-in id but
         * General: a built-in id is read by each program's locale and table
         * (LibreOffice showed [h]:mm:ss under id 46 as "01:30:00 AM"), the
         * code is not. */
        long fid = strcmp(code, "General") == 0 ? 0 : -1;
        for (size_t i = 0; i < wb->fmt_count && fid < 0; i++) {
            if (strcmp(wb->fmt_codes[i], code) == 0) fid = wb->fmt_ids[i];
        }
        if (fid < 0) {
            fid = 164;
            for (size_t i = 0; i < wb->fmt_count; i++) if (wb->fmt_ids[i] >= fid) fid = wb->fmt_ids[i] + 1;
            if (!numfmts) {
                /* numFmts comes first in a styleSheet */
                numfmts = xmlNewNode(root->ns, (const xmlChar *)"numFmts");
                if (root->children) xmlAddPrevSibling(root->children, numfmts);
                else xmlAddChild(root, numfmts);
            }
            xmlNodePtr f = xmlNewChild(numfmts, root->ns, (const xmlChar *)"numFmt", NULL);
            snprintf(buf, sizeof buf, "%ld", fid);
            xmlSetProp(f, (const xmlChar *)"numFmtId", (const xmlChar *)buf);
            xmlSetProp(f, (const xmlChar *)"formatCode", (const xmlChar *)code);
            snprintf(buf, sizeof buf, "%zu", wb->fmt_count + 1);
            xmlSetProp(numfmts, (const xmlChar *)"count", (const xmlChar *)buf);
            added = 1;
        }
        if (xlsx_attr_long(cand, "numFmtId") != fid) {
            snprintf(buf, sizeof buf, "%ld", fid);
            xmlSetProp(cand, (const xmlChar *)"numFmtId", (const xmlChar *)buf);
            xlsx_apply_flag(cand, "applyNumberFormat", fid);
        }
    }
    if (bold >= 0) {
        long was = xlsx_attr_long(cand, "fontId");
        xmlNodePtr bf = xlsx_nth_child(fonts, "font", was);
        if (!bf) bf = xlsx_nth_child(fonts, "font", 0);
        xmlNodePtr font = bf ? xlsx_copy_in(doc, root, bf) : xmlNewDocNode(doc, root->ns, (const xmlChar *)"font", NULL);
        for (xmlNodePtr c = font->children, next; c; c = next) {
            next = c->next;
            if (xlsx_is(c, "b")) {
                xmlUnlinkNode(c);
                xmlFreeNode(c);
            }
        }
        if (bold) {
            xmlNodePtr b = xmlNewDocNode(doc, root->ns, (const xmlChar *)"b", NULL);
            if (font->children) xmlAddPrevSibling(font->children, b);
            else xmlAddChild(font, b);
        }
        long id = xlsx_pool_index(doc, fonts, "font", font, was, &added);
        if (id != was) {
            snprintf(buf, sizeof buf, "%ld", id);
            xmlSetProp(cand, (const xmlChar *)"fontId", (const xmlChar *)buf);
            xlsx_apply_flag(cand, "applyFont", id);
        }
    }
    if (fill) {
        long was = xlsx_attr_long(cand, "fillId");
        xmlNodePtr fn = xmlNewDocNode(doc, root->ns, (const xmlChar *)"fill", NULL);
        xmlNodePtr pf = xmlNewChild(fn, root->ns, (const xmlChar *)"patternFill", NULL);
        if (strcmp(fill, "none") == 0) {
            xmlSetProp(pf, (const xmlChar *)"patternType", (const xmlChar *)"none");
        } else {
            char rgb[16];
            snprintf(rgb, sizeof rgb, "FF%s", fill);
            xmlSetProp(pf, (const xmlChar *)"patternType", (const xmlChar *)"solid");
            xmlNodePtr fg = xmlNewChild(pf, root->ns, (const xmlChar *)"fgColor", NULL);
            xmlSetProp(fg, (const xmlChar *)"rgb", (const xmlChar *)rgb);
            xmlNodePtr bg = xmlNewChild(pf, root->ns, (const xmlChar *)"bgColor", NULL);
            xmlSetProp(bg, (const xmlChar *)"indexed", (const xmlChar *)"64");
        }
        long id = xlsx_pool_index(doc, fills, "fill", fn, was, &added);
        if (id != was) {
            snprintf(buf, sizeof buf, "%ld", id);
            xmlSetProp(cand, (const xmlChar *)"fillId", (const xmlChar *)buf);
            xlsx_apply_flag(cand, "applyFill", id);
        }
    }
    long style = xlsx_pool_index(doc, cellxfs, "xf", cand, base, &added);
    if (added) {
        xmlChar *dumped = NULL;
        int dn = 0;
        xmlDocDumpMemory(doc, &dumped, &dn);
        if (dumped) {
            xlsx_part_replace(sp, (const char *)dumped, (size_t)dn);
            xmlFree(dumped);
        }
        xlsx_styles_forget(wb);
    }
    xmlFreeDoc(doc);
    return style;
}

/* A worksheet's children in the order its schema requires (CT_Worksheet):
 * Excel refuses a sheet whose children are out of it. */
static const char *const XLSX_WS_ORDER[] = {
    "sheetPr", "dimension", "sheetViews", "sheetFormatPr", "cols", "sheetData", "sheetCalcPr", "sheetProtection",
    "protectedRanges", "scenarios", "autoFilter", "sortState", "dataConsolidate", "customSheetViews", "mergeCells",
    "phoneticPr", "conditionalFormatting", "dataValidations", "hyperlinks", "printOptions", "pageMargins",
    "pageSetup", "headerFooter", "rowBreaks", "colBreaks", "customProperties", "cellWatches", "ignoredErrors",
    "smartTags", "drawing", "legacyDrawing", "legacyDrawingHF", "picture", "oleObjects", "controls",
    "webPublishItems", "tableParts", "extLst", NULL
};

static int xlsx_ws_rank(xmlNodePtr n) {
    if (n->type != XML_ELEMENT_NODE) return -1;
    for (int i = 0; XLSX_WS_ORDER[i]; i++) {
        if (xlsx_is(n, XLSX_WS_ORDER[i])) return i;
    }
    return -1;
}

/* `node` into the worksheet before the first child the schema puts after it */
static void xlsx_ws_place(xmlNodePtr root, xmlNodePtr node) {
    int rank = xlsx_ws_rank(node);
    for (xmlNodePtr c = root->children; c; c = c->next) {
        if (xlsx_ws_rank(c) > rank) {
            xmlAddPrevSibling(c, node);
            return;
        }
    }
    xmlAddChild(root, node);
}

static void xlsx_ws_remove(xmlNodePtr root, const char *name) {
    for (xmlNodePtr c = root->children, next; c; c = next) {
        next = c->next;
        if (xlsx_is(c, name)) {
            xmlUnlinkNode(c);
            xmlFreeNode(c);
        }
    }
}

/* The workbook's defined name `name` local to sheet `index` set to `refers`,
 * or removed when it is NULL, in definedNames (made after the sheet list
 * when absent). The sheets and names are read again after. 0 when the
 * workbook part cannot be parsed. */
static int xlsx_set_sheet_name(XlsxWorkbook *wb, const char *name, long index, const char *refers, int hidden) {
    XlsxPart *wbp = xlsx_find_part(wb, "xl/workbook.xml");
    xmlDocPtr doc = wbp ? xlsx_parse_part(wbp) : NULL;
    xmlNodePtr root = doc ? xmlDocGetRootElement(doc) : NULL;
    if (!root) {
        if (doc) xmlFreeDoc(doc);
        return 0;
    }
    xmlNodePtr names = NULL, after = NULL;
    for (xmlNodePtr n = root->children; n; n = n->next) {
        if (xlsx_is(n, "definedNames")) names = n;
        if (xlsx_is(n, "sheets") || xlsx_is(n, "functionGroups") || xlsx_is(n, "externalReferences")) after = n;
    }
    if (names) {
        for (xmlNodePtr d = names->children, next; d; d = next) {
            next = d->next;
            char *nm = xlsx_is(d, "definedName") ? xlsx_prop(d, "name") : NULL;
            char *ls = nm ? xlsx_prop(d, "localSheetId") : NULL;
            if (nm && ls && strcmp(nm, name) == 0 && strtol(ls, NULL, 10) == index) {
                xmlUnlinkNode(d);
                xmlFreeNode(d);
            }
            free(nm);
            free(ls);
        }
    }
    if (refers) {
        if (!names) {
            names = xmlNewDocNode(doc, root->ns, (const xmlChar *)"definedNames", NULL);
            if (after) xmlAddNextSibling(after, names);
            else xmlAddChild(root, names);
        }
        xmlNodePtr d = xmlNewTextChild(names, root->ns, (const xmlChar *)"definedName", (const xmlChar *)refers);
        char buf[32];
        xmlSetProp(d, (const xmlChar *)"name", (const xmlChar *)name);
        snprintf(buf, sizeof buf, "%ld", index);
        xmlSetProp(d, (const xmlChar *)"localSheetId", (const xmlChar *)buf);
        if (hidden) xmlSetProp(d, (const xmlChar *)"hidden", (const xmlChar *)"1");
    } else if (names && !xlsx_nth_child(names, "definedName", 0)) {
        xmlUnlinkNode(names);
        xmlFreeNode(names);
    }
    xmlChar *dumped = NULL;
    int dn = 0;
    xmlDocDumpMemory(doc, &dumped, &dn);
    xmlFreeDoc(doc);
    if (dumped) {
        xlsx_part_replace(wbp, (const char *)dumped, (size_t)dn);
        xmlFree(dumped);
    }
    xlsx_reload_sheets(wb);
    return 1;
}

/* days since 1970-01-01 (Howard Hinnant's days_from_civil) */
static long long xlsx_days(int y, int m, int d) {
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    long long yoe = y - era * 400;
    long long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/* A typed value as a serial and the format that shows it. 1 done; 0 with
 * *why for what a cell cannot hold; -1 when the value is not a typed one. */
static int xlsx_serial_of(XlsxWorkbook *wb, Value v, double *serial, const char **code, char *why, size_t wn) {
    if (v.kind == VALUE_DURATION) {
        Duration d = v.as.duration;
        if (d.years || d.months) {
            snprintf(why, wn, "a duration of months or years has no length in days, so no cell can hold it");
            return 0;
        }
        double secs = (double)d.weeks * 604800.0 + (double)d.days * 86400.0 + d.hours * 3600.0 + d.minutes * 60.0 +
                      d.seconds;
        *serial = secs / 86400.0;
        *code = "[h]:mm:ss";
        return 1;
    }
    if (v.kind != VALUE_DATETIME) return -1;
    DateTime t = v.as.datetime;
    double frac = (t.hour * 3600.0 + t.minute * 60.0 + t.second) / 86400.0;
    if (t.time_only) {
        *serial = frac;
        *code = "hh:mm:ss";
        return 1;
    }
    xlsx_load_styles(wb);
    long long days = xlsx_days(t.year, t.precision >= PREC_MONTH ? t.month : 1, t.precision >= PREC_DAY ? t.day : 1);
    long long s;
    if (wb->date1904) {
        s = days + 24107;
        if (s < 0) {
            snprintf(why, wn, "a 1904-system workbook holds no date before 1904-01-01");
            return 0;
        }
    } else {
        s = days + 25569;
        if (s <= 60) s = days + 25568;      /* before Excel's phantom 1900-02-29 */
        if (s < 1) {
            snprintf(why, wn, "a spreadsheet holds no date before 1900-01-01");
            return 0;
        }
    }
    *serial = (double)s + (t.precision >= PREC_HOUR ? frac : 0);
    *code = t.precision >= PREC_HOUR ? "yyyy-mm-dd hh:mm:ss" : "yyyy-mm-dd";
    return 1;
}

static void xlsx_col_letters(long col, char *out) {
    char tmp[8];
    int n = 0;
    long c = col + 1;
    while (c > 0 && n < 7) {
        tmp[n++] = (char)('A' + (c - 1) % 26);
        c = (c - 1) / 26;
    }
    for (int i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
    out[n] = '\0';
}

/* The <c> for `ref`, made when absent: in its row in column order, the row
 * made in row order when absent, and <dimension> widened to hold it. */
static xmlNodePtr xlsx_cell_node(xmlDocPtr doc, const char *ref, int create) {
    long col = 0, row = 0;
    if (!xlsx_parse_ref(ref, &col, &row)) return NULL;
    xmlNodePtr root = xmlDocGetRootElement(doc);
    xmlNodePtr data = NULL, dim = NULL;
    for (xmlNodePtr n = root ? root->children : NULL; n; n = n->next) {
        if (xlsx_is(n, "sheetData")) data = n;
        if (xlsx_is(n, "dimension")) dim = n;
    }
    if (!data) return NULL;
    xmlNodePtr rnode = NULL, after_row = NULL;
    for (xmlNodePtr r = data->children; r; r = r->next) {
        if (!xlsx_is(r, "row")) continue;
        char *rv = xlsx_prop(r, "r");
        long rn = rv ? strtol(rv, NULL, 10) : 0;
        free(rv);
        if (rn == row) { rnode = r; break; }
        if (rn < row) after_row = r;
        else break;
    }
    if (!rnode) {
        if (!create) return NULL;
        char buf[24];
        snprintf(buf, sizeof buf, "%ld", row);
        rnode = xmlNewNode(data->ns, (const xmlChar *)"row");
        xmlSetProp(rnode, (const xmlChar *)"r", (const xmlChar *)buf);
        if (after_row) xmlAddNextSibling(after_row, rnode);
        else if (data->children) xmlAddPrevSibling(data->children, rnode);
        else xmlAddChild(data, rnode);
    }
    xmlNodePtr after = NULL;
    for (xmlNodePtr c = rnode->children; c; c = c->next) {
        if (!xlsx_is(c, "c")) continue;
        char *cv = xlsx_prop(c, "r");
        long cc = 0, cr = 0;
        int ok = cv && xlsx_parse_ref(cv, &cc, &cr);
        free(cv);
        if (!ok) continue;
        if (cc == col) return c;
        if (cc < col) after = c;
        else break;
    }
    if (!create) return NULL;
    xmlNodePtr cnode = xmlNewNode(data->ns, (const xmlChar *)"c");
    xmlSetProp(cnode, (const xmlChar *)"r", (const xmlChar *)ref);
    if (after) xmlAddNextSibling(after, cnode);
    else if (rnode->children) xmlAddPrevSibling(rnode->children, cnode);
    else xmlAddChild(rnode, cnode);
    if (dim) {
        char *dv = xlsx_prop(dim, "ref");
        long c0 = col, r0 = row, c1 = col, r1 = row;
        if (dv) {
            char *colon = strchr(dv, ':');
            long a = 0, b = 0;
            if (colon) *colon = '\0';
            if (xlsx_parse_ref(dv, &a, &b)) { c0 = a < c0 ? a : c0; r0 = b < r0 ? b : r0; c1 = a > c1 ? a : c1; r1 = b > r1 ? b : r1; }
            if (colon && xlsx_parse_ref(colon + 1, &a, &b)) { c0 = a < c0 ? a : c0; r0 = b < r0 ? b : r0; c1 = a > c1 ? a : c1; r1 = b > r1 ? b : r1; }
            free(dv);
        }
        char l0[8], l1[8], buf[48];
        xlsx_col_letters(c0, l0);
        xlsx_col_letters(c1, l1);
        if (c0 == c1 && r0 == r1) snprintf(buf, sizeof buf, "%s%ld", l0, r0);
        else snprintf(buf, sizeof buf, "%s%ld:%s%ld", l0, r0, l1, r1);
        xmlSetProp(dim, (const xmlChar *)"ref", (const xmlChar *)buf);
    }
    return cnode;
}

#endif /* HAVE_ZLIB && HAVE_LIBXML2: creating */

#if HAVE_ZLIB && HAVE_LIBXML2   /* xlsx.try_open's, which needs both */
/* {ok, value, workbook, message}: the try_decode shape, whose field is
 * `value` (gap G15 from the gBASIC books), and `workbook`, the name it had,
 * the same handle, kept so programs written against it still run. */
static Value xlsx_try_result(int ok, Value workbook, const char *message) {
    RecordField *fields = calloc(4, sizeof(RecordField));
    if (!fields) {
        abort();
    }
    fields[0].name = field_name_new("ok");
    fields[0].value = cell_alloc();
    *fields[0].value = value_bool(ok);
    fields[1].name = field_name_new("value");
    fields[1].value = cell_alloc();
    *fields[1].value = value_copy(workbook);
    fields[2].name = field_name_new("workbook");
    fields[2].value = cell_alloc();
    *fields[2].value = workbook;
    fields[3].name = field_name_new("message");
    fields[3].value = cell_alloc();
    *fields[3].value = value_string(message);
    return value_record(fields, 4);
}
#endif

static Value xlsx_eval_call(AstExpr *expr) {
    const char *name = expr->as.call.name;

#if !HAVE_ZLIB || !HAVE_LIBXML2
    (void)name;
    return xlsx_raise("xlsx support is not available in this build; "
                      "install zlib and libxml2 development files and rebuild");
#else

    /* `open` and `try_open` share ONE path, so the two can never disagree about
     * what is readable -- the failure mode that makes a "try_" twin worse than
     * useless is one that accepts a file its raising sibling rejects, or reports
     * a different reason for the same file. `fname` is only for the message. */
    if (CALL_IS(expr, open) || CALL_IS(expr, try_open)) {
        int trying = CALL_IS(expr, try_open);
        const char *fname = trying ? "xlsx.try_open" : "xlsx.open";
        char m[512];
        if (expr->as.call.args.count != 1) {
            snprintf(m, sizeof m, "%s expects one argument (a path)", fname);
            return xlsx_raise(m);
        }
        Value pathv = eval_expr(expr->as.call.args.items[0]);
        if (error_action_pending()) {
            value_free(pathv);
            return value_null();
        }
        /* A non-path argument RAISES from both, exactly as try_decode raises on a
         * non-string: that is a bug in the caller, not a bad workbook. The record
         * reports on the CONTENT of a file, and there is no file here. */
        if (pathv.kind != VALUE_STRING && pathv.kind != VALUE_FILE) {
            value_free(pathv);
            snprintf(m, sizeof m, "%s expects a path string", fname);
            return xlsx_raise(m);
        }
        const char *path = pathv.kind == VALUE_FILE ? pathv.as.file_path : pathv.as.string;

        const char *failure = NULL;
        unsigned char *buf = NULL;
        long size = 0;
        FILE *f = fopen(path, "rb");
        if (!f) {
            snprintf(m, sizeof m, "%s: cannot read %s", fname, path);
            failure = m;
        } else if (fseek(f, 0, SEEK_END) != 0) {
            fclose(f); f = NULL;
            snprintf(m, sizeof m, "%s: file is not seekable", fname);
            failure = m;
        } else if ((size = ftell(f)) < 0) {
            fclose(f); f = NULL;
            snprintf(m, sizeof m, "%s: cannot determine file size", fname);
            failure = m;
        } else {
            rewind(f);
            buf = malloc((size_t)size ? (size_t)size : 1);
            if (!buf) {
                abort();
            }
            size_t got = fread(buf, 1, (size_t)size, f);
            fclose(f); f = NULL;
            if (got != (size_t)size) {
                free(buf); buf = NULL;
                snprintf(m, sizeof m, "%s: short read", fname);
                failure = m;
            }
        }

        XlsxPart *parts = NULL;
        size_t part_count = 0;
        if (!failure) {
            const char *err = NULL;
            int ok = xlsx_read_container(buf, (size_t)size, &parts, &part_count, &err);
            free(buf);
            buf = NULL;
            if (!ok) {
                snprintf(m, sizeof m, "%s", err ? err : "unreadable container");
                failure = m;
            }
        }

        if (failure) {
            value_free(pathv);
            if (!trying) {
                return xlsx_raise(failure);
            }
            return xlsx_try_result(0, value_null(), failure);
        }

        XlsxWorkbook *wb = calloc(1, sizeof *wb);
        if (!wb) {
            abort();
        }
        wb->ref_count = 1;
        wb->path = copy_string(path);
        wb->parts = parts;
        wb->part_count = part_count;
        value_free(pathv);

        xlsx_load_shared(wb);
        xlsx_load_sheets(wb);
        Value book = value_workbook(wb);
        if (!trying) {
            return book;
        }
        return xlsx_try_result(1, book, "");
    }

    if (CALL_IS(expr, sheets)) {
        if (expr->as.call.args.count != 1) {
            return xlsx_raise("xlsx.sheets expects one argument (a workbook)");
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        if (wbv.kind != VALUE_WORKBOOK) {
            value_free(wbv);
            return xlsx_raise("xlsx.sheets expects a workbook");
        }
        XlsxWorkbook *wb = wbv.as.workbook;
        Value *items = wb->sheet_count ? calloc(wb->sheet_count, sizeof(Value)) : NULL;
        if (wb->sheet_count && !items) {
            abort();
        }
        for (size_t i = 0; i < wb->sheet_count; i++) {
            items[i] = value_string(wb->sheets[i].name);
        }
        Value out = value_array(items, wb->sheet_count);
        value_free(wbv);
        return out;
    }

    /* Every retained part, in container order, with its byte length and whether
     * anything has interpreted it. Exists so that "the reader discards nothing"
     * is a testable claim rather than a promise (§13.A). */
    if (CALL_IS(expr, parts)) {
        if (expr->as.call.args.count != 1) {
            return xlsx_raise("xlsx.parts expects one argument (a workbook)");
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        if (wbv.kind != VALUE_WORKBOOK) {
            value_free(wbv);
            return xlsx_raise("xlsx.parts expects a workbook");
        }
        XlsxWorkbook *wb = wbv.as.workbook;
        Value *items = wb->part_count ? calloc(wb->part_count, sizeof(Value)) : NULL;
        if (wb->part_count && !items) {
            abort();
        }
        for (size_t i = 0; i < wb->part_count; i++) {
            RecordField *fields = calloc(3, sizeof(RecordField));
            if (!fields) {
                abort();
            }
            fields[0].name = field_name_new("name");
            fields[0].value = cell_alloc();
            *fields[0].value = value_string(wb->parts[i].name);
            fields[1].name = field_name_new("bytes");
            fields[1].value = cell_alloc();
            *fields[1].value = value_number_exact((long long)wb->parts[i].length);
            fields[2].name = field_name_new("modelled");
            fields[2].value = cell_alloc();
            *fields[2].value = value_bool(wb->parts[i].modelled);
            items[i] = value_record(fields, 3);
        }
        Value out = value_array(items, wb->part_count);
        value_free(wbv);
        return out;
    }

    /* The raw decompressed bytes of one part, as a binary-safe string. The
     * escape hatch for anything the model does not cover, and the mechanism a
     * round-trip test uses to prove a part survived unchanged. */
    if (CALL_IS(expr, part)) {
        if (expr->as.call.args.count != 2) {
            return xlsx_raise("xlsx.part expects two arguments (a workbook and a part name)");
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        Value namev = eval_expr(expr->as.call.args.items[1]);
        if (wbv.kind != VALUE_WORKBOOK || namev.kind != VALUE_STRING) {
            value_free(wbv);
            value_free(namev);
            return xlsx_raise("xlsx.part expects a workbook and a part name");
        }
        XlsxPart *p = xlsx_find_part(wbv.as.workbook, namev.as.string);
        Value out;
        if (!p) {
            out = value_unknown();
        } else {
            out = value_string_n((const char *)p->data, p->length);
        }
        value_free(wbv);
        value_free(namev);
        return out;
    }

    /* Every populated cell of a sheet, in document order. Sparse by
     * construction: empty cells are absent, not unknown-valued. */
    if (CALL_IS(expr, cells) || CALL_IS(expr, cell)) {
        int one = CALL_IS(expr, cell);
        size_t want_args = one ? 3 : 2;
        if (expr->as.call.args.count != want_args) {
            return xlsx_raise(one
                ? "xlsx.cell expects three arguments (workbook, sheet, ref)"
                : "xlsx.cells expects two arguments (workbook, sheet)");
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        Value shv = eval_expr(expr->as.call.args.items[1]);
        Value refv = value_null();
        if (one) {
            refv = eval_expr(expr->as.call.args.items[2]);
        }
        if (wbv.kind != VALUE_WORKBOOK || shv.kind != VALUE_STRING ||
            (one && refv.kind != VALUE_STRING)) {
            value_free(wbv);
            value_free(shv);
            value_free(refv);
            return xlsx_raise("xlsx: expects a workbook, a sheet name, and (for cell) a ref");
        }
        XlsxWorkbook *wb = wbv.as.workbook;
        XlsxSheet *sheet = xlsx_find_sheet(wb, shv.as.string);
        if (!sheet) {
            char message[256];
            snprintf(message, sizeof message, "xlsx: no such sheet: %s", shv.as.string);
            value_free(wbv);
            value_free(shv);
            value_free(refv);
            return xlsx_raise(message);
        }
        if (!sheet->part) {
            /* A macro/module sheet has no cells; answer as for an empty sheet,
             * which is the same answer a caller gets for an absent cell. */
            value_free(wbv);
            value_free(shv);
            value_free(refv);
            return one ? value_unknown() : value_array(NULL, 0);
        }
        XlsxPart *sp = xlsx_find_part(wb, sheet->part);
        if (!sp) {
            value_free(wbv);
            value_free(shv);
            value_free(refv);
            return xlsx_raise("xlsx: sheet part missing from the container");
        }
        xmlDocPtr doc = xlsx_parse_part(sp);
        if (!doc) {
            value_free(wbv);
            value_free(shv);
            value_free(refv);
            return xlsx_raise("xlsx: sheet part is not well-formed XML");
        }

        Value *items = NULL;
        size_t count = 0, cap = 0;
        Value found = value_unknown();
        xmlNodePtr root = xmlDocGetRootElement(doc);
        /* Shared-formula masters, collected before the walk so continuations
         * can be reported as the formula they stand for. */
        XlsxShared shared;
        xlsx_shared_collect(root, &shared);
        for (xmlNodePtr n = root ? root->children : NULL; n; n = n->next) {
            if (!xlsx_is(n, "sheetData")) {
                continue;
            }
            for (xmlNodePtr r = n->children; r; r = r->next) {
                if (!xlsx_is(r, "row")) {
                    continue;
                }
                for (xmlNodePtr c = r->children; c; c = c->next) {
                    if (!xlsx_is(c, "c")) {
                        continue;
                    }
                    if (one) {
                        char *cref = xlsx_prop(c, "r");
                        int hit = cref && strcmp(cref, refv.as.string) == 0;
                        free(cref);
                        if (!hit) {
                            continue;
                        }
                        value_free(found);
                        found = xlsx_cell_record(wb, c, &shared);
                        continue;
                    }
                    if (count == cap) {
                        cap = cap ? cap * 2 : 32;
                        Value *g = realloc(items, cap * sizeof(Value));
                        if (!g) {
                            abort();
                        }
                        items = g;
                    }
                    items[count++] = xlsx_cell_record(wb, c, &shared);
                }
            }
        }
        xlsx_shared_free(&shared);
        xmlFreeDoc(doc);
        value_free(wbv);
        value_free(shv);
        value_free(refv);
        if (one) {
            free(items);
            return found;
        }
        value_free(found);
        return value_array(items, count);
    }

    /* The USED range, computed from the cells actually present rather than read
     * from <dimension>: that attribute is a hint Excel writes and other
     * producers get wrong or omit, so trusting it would make the answer depend
     * on who wrote the file. */
    if (CALL_IS(expr, dims)) {
        if (expr->as.call.args.count != 2) {
            return xlsx_raise("xlsx.dims expects two arguments (workbook, sheet)");
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        Value shv = eval_expr(expr->as.call.args.items[1]);
        if (wbv.kind != VALUE_WORKBOOK || shv.kind != VALUE_STRING) {
            value_free(wbv);
            value_free(shv);
            return xlsx_raise("xlsx.dims expects a workbook and a sheet name");
        }
        XlsxWorkbook *wb = wbv.as.workbook;
        XlsxSheet *sheet = xlsx_find_sheet(wb, shv.as.string);
        if (!sheet) {
            char message[256];
            snprintf(message, sizeof message, "xlsx: no such sheet: %s", shv.as.string);
            value_free(wbv);
            value_free(shv);
            return xlsx_raise(message);
        }
        /* A partless (macro/module) sheet leaves sp NULL, so the scan below
         * finds nothing and the record reports an empty sheet -- correct. */
        XlsxPart *sp = sheet->part ? xlsx_find_part(wb, sheet->part) : NULL;
        xmlDocPtr doc = sp ? xlsx_parse_part(sp) : NULL;
        long min_r = 0, max_r = 0, min_c = 0, max_c = 0, seen = 0;
        xmlNodePtr root = doc ? xmlDocGetRootElement(doc) : NULL;
        for (xmlNodePtr n = root ? root->children : NULL; n; n = n->next) {
            if (!xlsx_is(n, "sheetData")) {
                continue;
            }
            for (xmlNodePtr r = n->children; r; r = r->next) {
                if (!xlsx_is(r, "row")) {
                    continue;
                }
                for (xmlNodePtr c = r->children; c; c = c->next) {
                    if (!xlsx_is(c, "c")) {
                        continue;
                    }
                    char *ref = xlsx_prop(c, "r");
                    long col = 0, row = 0;
                    if (ref && xlsx_parse_ref(ref, &col, &row)) {
                        if (!seen) {
                            min_r = max_r = row;
                            min_c = max_c = col;
                            seen = 1;
                        } else {
                            if (row < min_r) min_r = row;
                            if (row > max_r) max_r = row;
                            if (col < min_c) min_c = col;
                            if (col > max_c) max_c = col;
                        }
                    }
                    free(ref);
                }
            }
        }
        if (doc) {
            xmlFreeDoc(doc);
        }
        RecordField *fields = calloc(5, sizeof(RecordField));
        if (!fields) {
            abort();
        }
        fields[0].name = field_name_new("cells");
        fields[0].value = cell_alloc();
        *fields[0].value = value_bool(seen != 0);
        fields[1].name = field_name_new("first_row");
        fields[1].value = cell_alloc();
        *fields[1].value = value_number_exact((long long)min_r);
        fields[2].name = field_name_new("last_row");
        fields[2].value = cell_alloc();
        *fields[2].value = value_number_exact((long long)max_r);
        fields[3].name = field_name_new("first_col");
        fields[3].value = cell_alloc();
        *fields[3].value = value_number_exact((long long)min_c);
        fields[4].name = field_name_new("last_col");
        fields[4].value = cell_alloc();
        *fields[4].value = value_number_exact((long long)max_c);
        value_free(wbv);
        value_free(shv);
        return value_record(fields, 5);
    }

    /* Set a cell's value, regenerating only that sheet's part.
     *
     * A written cell's CACHED VALUE and FORMULA go out of step the moment one
     * changes: writing a literal over a formula cell must drop the <f>, or
     * Excel recalculates and silently reverts the edit. Until the recalc engine
     * exists (§13.D) this refuses to write over a formula rather than guess
     * which the caller meant. */
    /* xlsx.new([first sheet]) -> a workbook with one empty sheet (G14) */
    if (CALL_IS(expr, new)) {
        if (expr->as.call.args.count > 1) {
            return xlsx_raise("xlsx.new expects at most one argument, the first sheet's name");
        }
        char first[256] = "Sheet1";
        if (expr->as.call.args.count == 1) {
            Value nv = eval_expr(expr->as.call.args.items[0]);
            if (nv.kind != VALUE_STRING) {
                value_free(nv);
                return xlsx_raise("xlsx.new: the sheet name must be text");
            }
            snprintf(first, sizeof first, "%s", nv.as.string);
            value_free(nv);
        }
        XlsxWorkbook *wb = xlsx_new_workbook(first);
        if (strcmp(wb->sheet_count ? wb->sheets[0].name : "", first) != 0) {
            xlsx_workbook_release(wb);
            return xlsx_raise("xlsx.new: a sheet name is 1 to 31 characters, none of [ ] : * ? / \\");
        }
        return value_workbook(wb);
    }

    /* xlsx.add_sheet(wb, name) -> true; the sheet is last in tab order */
    if (CALL_IS(expr, add_sheet)) {
        if (expr->as.call.args.count != 2) {
            return xlsx_raise("xlsx.add_sheet expects a workbook and a sheet name");
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        Value nv = eval_expr(expr->as.call.args.items[1]);
        if (wbv.kind != VALUE_WORKBOOK || nv.kind != VALUE_STRING) {
            value_free(wbv); value_free(nv);
            return xlsx_raise("xlsx.add_sheet expects a workbook and a sheet name");
        }
        char why[300], m[400];
        int ok = xlsx_add_sheet(wbv.as.workbook, nv.as.string, why, sizeof why);
        if (!ok) {
            snprintf(m, sizeof m, "xlsx.add_sheet: %s", why);
        }
        value_free(wbv); value_free(nv);
        return ok ? value_bool(1) : xlsx_raise(m);
    }

    if (CALL_IS(expr, set) || CALL_IS(expr, set_formula)) {
        int formula_mode = CALL_IS(expr, set_formula);
        size_t argc = expr->as.call.args.count;
        const char *verb = formula_mode ? "xlsx.set_formula" : "xlsx.set";
        if (argc != 4 && argc != 5) {
            return xlsx_raise(formula_mode ? "xlsx.set_formula expects four arguments (workbook, sheet, ref, formula), "
                                             "and optionally { format, bold, fill }"
                                           : "xlsx.set expects four arguments (workbook, sheet, ref, value), and "
                                             "optionally { format, bold, fill }");
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        Value shv = eval_expr(expr->as.call.args.items[1]);
        Value refv = eval_expr(expr->as.call.args.items[2]);
        Value newv = eval_expr(expr->as.call.args.items[3]);
        /* The options (G55): what the cell's style changes to, each one kept
         * as it was when not named. A closed set, refused by name. */
        char fmt_given[256] = "", fill_given[8] = "";
        int bold_given = -1;
        if (argc == 5) {
            Value ov = eval_expr(expr->as.call.args.items[4]);
            char m[300] = "";
            if (ov.kind != VALUE_RECORD) {
                snprintf(m, sizeof m, "%s: the options are a record, such as { format: \"#,##0.00\", bold: true, "
                         "fill: \"D9D9D9\" }", verb);
            }
            for (size_t i = 0; !m[0] && i < ov.as.record.count; i++) {
                const char *fname = ov.as.record.fields[i].name;
                Value *fv = ov.as.record.fields[i].value;
                if (strcmp(fname, "format") == 0) {
                    if (fv->kind != VALUE_STRING || !fv->as.string[0] ||
                        string_length(fv->as.string) != strlen(fv->as.string) || strlen(fv->as.string) >= sizeof fmt_given) {
                        snprintf(m, sizeof m, "%s: format is an Excel number format code, such as \"#,##0.00\"", verb);
                    } else {
                        snprintf(fmt_given, sizeof fmt_given, "%s", fv->as.string);
                    }
                } else if (strcmp(fname, "bold") == 0) {
                    if (fv->kind != VALUE_BOOL) snprintf(m, sizeof m, "%s: bold is true or false", verb);
                    else bold_given = fv->as.boolean ? 1 : 0;
                } else if (strcmp(fname, "fill") == 0) {
                    const char *h = fv->kind == VALUE_STRING ? fv->as.string : "";
                    if (*h == '#') h++;
                    int hex = strlen(h) == 6;
                    for (int k = 0; hex && k < 6; k++) hex = isxdigit((unsigned char)h[k]) != 0;
                    if (fv->kind == VALUE_STRING && strcmp(fv->as.string, "none") == 0) {
                        snprintf(fill_given, sizeof fill_given, "none");
                    } else if (!hex) {
                        snprintf(m, sizeof m, "%s: fill is a colour as six hex digits, red green blue, such as "
                                 "\"D9D9D9\" (a light grey), or \"none\"", verb);
                    } else {
                        for (int k = 0; k < 6; k++) fill_given[k] = (char)toupper((unsigned char)h[k]);
                        fill_given[6] = '\0';
                    }
                } else {
                    snprintf(m, sizeof m, "%s: unknown option '%s' (known: format, bold, fill)", verb, fname);
                }
            }
            value_free(ov);
            if (m[0]) {
                value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
                return xlsx_raise(m);
            }
        }
        if (wbv.kind != VALUE_WORKBOOK || shv.kind != VALUE_STRING || refv.kind != VALUE_STRING) {
            value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
            return xlsx_raise("xlsx.set expects a workbook, a sheet name and a ref");
        }
        /* REFUSED, NOT TRUNCATED, for PostgreSQL's reason one format along.
         * gBASIC strings are counted and carry an interior NUL everywhere in
         * the language; a spreadsheet cell cannot hold one, because xlsx is
         * XML in a zip and XML 1.0's `Char` production EXCLUDES #x0. Measured
         * before this check existed: setting `"a" + chr(0) + "b"`, saving and
         * reopening gave back ONE byte, with nothing raised -- a value
         * silently shortened inside a spreadsheet, which is the worst place
         * for it, since nothing downstream can tell a truncated cell from a
         * short one.
         *
         * `sqlite` was repaired rather than made to refuse because SQLite
         * really can store the bytes. Here there is nothing to repair: the
         * file format forbids it. */
        if (newv.kind == VALUE_STRING &&
            string_length(newv.as.string) != strlen(newv.as.string)) {
            value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
            return xlsx_raise("a cell cannot hold an interior NUL: xlsx is XML, "
                              "and XML forbids that byte; encode it (hex_encode) "
                              "or strip it first");
        }
        XlsxWorkbook *wb = wbv.as.workbook;
        XlsxSheet *sheet = xlsx_find_sheet(wb, shv.as.string);
        if (!sheet) {
            char message[256];
            snprintf(message, sizeof message, "xlsx: no such sheet: %s", shv.as.string);
            value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
            return xlsx_raise(message);
        }
        /* Reads treat a partless sheet as empty, but a WRITE has nowhere to go:
         * there is no worksheet part to put the cell in. Refuse with the actual
         * reason rather than claiming the sheet does not exist. */
        if (!sheet->part) {
            char message[256];
            snprintf(message, sizeof message,
                     "xlsx.set: sheet %s has no worksheet part (it is a macro or "
                     "module sheet); nothing can be written to it", shv.as.string);
            value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
            return xlsx_raise(message);
        }
        XlsxPart *sp = xlsx_find_part(wb, sheet->part);
        if (!sp) {
            value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
            return xlsx_raise("xlsx: sheet part missing from the container");
        }
        xmlDocPtr doc = xlsx_parse_part(sp);
        if (!doc) {
            value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
            return xlsx_raise("xlsx: sheet part is not well-formed XML");
        }

        xmlNodePtr target = NULL;
        xmlNodePtr root = xmlDocGetRootElement(doc);
        for (xmlNodePtr n = root ? root->children : NULL; n && !target; n = n->next) {
            if (!xlsx_is(n, "sheetData")) {
                continue;
            }
            for (xmlNodePtr r = n->children; r && !target; r = r->next) {
                if (!xlsx_is(r, "row")) {
                    continue;
                }
                for (xmlNodePtr c = r->children; c; c = c->next) {
                    if (!xlsx_is(c, "c")) {
                        continue;
                    }
                    char *cref = xlsx_prop(c, "r");
                    int hit = cref && strcmp(cref, refv.as.string) == 0;
                    free(cref);
                    if (hit) {
                        target = c;
                        break;
                    }
                }
            }
        }
        if (!target) {
            /* Placed in its row in column order, the row made in row order
             * when absent (G14): it used to be refused */
            long cc = 0, cr = 0;
            if (!xlsx_parse_ref(refv.as.string, &cc, &cr)) {
                xmlFreeDoc(doc);
                char m[200];
                snprintf(m, sizeof m, "xlsx.set: %s is not a cell reference such as B7", refv.as.string);
                value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
                return xlsx_raise(m);
            }
            target = xlsx_cell_node(doc, refv.as.string, 1);
            if (!target) {
                xmlFreeDoc(doc);
                value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
                return xlsx_raise("xlsx.set: the sheet has no sheetData to hold the cell");
            }
        }

        int has_formula = 0;
        for (xmlNodePtr k = target->children; k; k = k->next) {
            if (xlsx_is(k, "f")) {
                has_formula = 1;
            }
        }
        if (has_formula && !formula_mode) {
            xmlFreeDoc(doc);
            value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
            return xlsx_raise("xlsx.set: refusing to overwrite a formula cell; "
                              "the formula would recalculate and revert the value");
        }

        /* Rewrite the cell: drop existing children, set type and <v>. */
        xmlNodePtr child = target->children;
        while (child) {
            xmlNodePtr next = child->next;
            xmlUnlinkNode(child);
            xmlFreeNode(child);
            child = next;
        }
        char buf[64];
        double serial = 0;
        const char *code = NULL;
        char why[300] = "";
        int typed = formula_mode ? -1 : xlsx_serial_of(wb, newv, &serial, &code, why, sizeof why);
        char money_code[64];
        if (!formula_mode && newv.kind == VALUE_MONEY) {
            /* the amount, and its currency in the format: a cell holds no currency */
            char amount[96];
            money_render(newv.as.money, newv.as.money.exponent, amount, sizeof amount);
            serial = strtod(amount, NULL);
            const char *alpha = currency_alpha_of(newv.as.money.currency);
            char zeros[24] = "";
            for (int z = 0; z < newv.as.money.exponent && z < 20; z++) zeros[z] = '0';
            snprintf(money_code, sizeof money_code, "#,##0%s%s \"%s\"", newv.as.money.exponent ? "." : "", zeros,
                     alpha ? alpha : "");
            code = money_code;
            typed = 1;
        }
        if (typed == 0) {
            xmlFreeDoc(doc);
            char m[400];
            snprintf(m, sizeof m, "xlsx.set: %s", why);
            value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
            return xlsx_raise(m);
        }
        if (fmt_given[0]) {
            code = fmt_given;
        }
        if (code || bold_given >= 0 || fill_given[0]) {
            long base = xlsx_attr_long(target, "s");
            long style = xlsx_style_derive(wb, base, code, bold_given, fill_given[0] ? fill_given : NULL, why,
                                           sizeof why);
            if (style < 0) {
                xmlFreeDoc(doc);
                char m[400];
                snprintf(m, sizeof m, "%s: %s", verb, why);
                value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
                return xlsx_raise(m);
            }
            snprintf(buf, sizeof buf, "%ld", style);
            xmlSetProp(target, (const xmlChar *)"s", (const xmlChar *)buf);
        }
        if (formula_mode) {
            if (newv.kind != VALUE_STRING || !*newv.as.string) {
                xmlFreeDoc(doc);
                value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
                return xlsx_raise("xlsx.set_formula: the formula must be text, such as \"SUM(B2:B9)\"");
            }
            /* no cached value: recalc computes it, and a reader that does
             * not calculate sees the cell empty rather than wrong */
            xmlUnsetProp(target, (const xmlChar *)"t");
            const char *f = newv.as.string[0] == '=' ? newv.as.string + 1 : newv.as.string;
            xmlNewTextChild(target, NULL, (const xmlChar *)"f", (const xmlChar *)f);
        } else if (typed == 1) {
            xmlUnsetProp(target, (const xmlChar *)"t");
            snprintf(buf, sizeof buf, "%.15g", serial);
            xmlNewChild(target, NULL, (const xmlChar *)"v", (const xmlChar *)buf);
        } else if (newv.kind == VALUE_NUMBER) {
            xmlUnsetProp(target, (const xmlChar *)"t");
            snprintf(buf, sizeof buf, "%.15g", newv.as.num.value);
            xmlNewChild(target, NULL, (const xmlChar *)"v", (const xmlChar *)buf);
        } else if (newv.kind == VALUE_BOOL) {
            xmlSetProp(target, (const xmlChar *)"t", (const xmlChar *)"b");
            xmlNewChild(target, NULL, (const xmlChar *)"v",
                        (const xmlChar *)(newv.as.boolean ? "1" : "0"));
        } else if (newv.kind == VALUE_STRING) {
            /* inlineStr rather than a shared-string index: appending to the
             * shared table would renumber nothing but would make this edit
             * depend on a second part staying in step. Inline is self-contained
             * and Excel accepts it everywhere. */
            xmlSetProp(target, (const xmlChar *)"t", (const xmlChar *)"inlineStr");
            xmlNodePtr is = xmlNewChild(target, NULL, (const xmlChar *)"is", NULL);
            xmlNewChild(is, NULL, (const xmlChar *)"t", (const xmlChar *)newv.as.string);
        } else {
            xmlFreeDoc(doc);
            value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
            return xlsx_raise("xlsx.set: value must be a number, boolean, text, date, datetime, time, duration or money");
        }

        xmlChar *dumped = NULL;
        int dumped_len = 0;
        xmlDocDumpMemory(doc, &dumped, &dumped_len);
        xmlFreeDoc(doc);
        if (!dumped) {
            value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
            return xlsx_raise("xlsx.set: could not serialize the sheet");
        }
        xlsx_part_replace(sp, (const char *)dumped, (size_t)dumped_len);
        xmlFree(dumped);

        value_free(wbv); value_free(shv); value_free(refv); value_free(newv);
        return value_bool(1);
    }

    /* What makes a worksheet readable (G55 from the gBASIC books): column
     * widths, rows and columns frozen in view, and a filter over a range.
     * Each rewrites that sheet's part alone, its element put where the
     * schema orders it, since Excel refuses a worksheet whose children are
     * out of order. Each replaces what was set before. */
    if (CALL_IS(expr, column_widths) || CALL_IS(expr, freeze) || CALL_IS(expr, filter)) {
        int widths = name[0] == 'c', freeze = name[1] == 'r';
        char verb[40], m[600] = "";
        snprintf(verb, sizeof verb, "xlsx.%s", name);
        size_t argc = expr->as.call.args.count;
        if (argc != (size_t)(freeze ? 4 : 3)) {
            snprintf(m, sizeof m, "%s expects %s", verb,
                     widths ? "a workbook, a sheet name and the widths, such as [12, 30, 14] (characters, from A)"
                     : freeze ? "a workbook, a sheet name, the rows and the columns to keep in view"
                              : "a workbook, a sheet name and a range, such as \"A1:F40\" (its heading row first)");
            return xlsx_raise(m);
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        Value shv = eval_expr(expr->as.call.args.items[1]);
        Value av = eval_expr(expr->as.call.args.items[2]);
        Value bv = freeze ? eval_expr(expr->as.call.args.items[3]) : value_null();
        long rows = 0, cols = 0, c0 = 0, r0 = 0, c1 = 0, r1 = 0;
        if (wbv.kind != VALUE_WORKBOOK || shv.kind != VALUE_STRING) {
            snprintf(m, sizeof m, "%s expects a workbook and a sheet name first", verb);
        } else if (widths) {
            if (av.kind != VALUE_ARRAY) {
                snprintf(m, sizeof m, "%s: the widths are a list of numbers, such as [12, 30, 14] (characters, "
                         "from column A)", verb);
            }
            for (size_t i = 0; !m[0] && i < av.as.array.store->count; i++) {
                Value *w = &av.as.array.store->items[i];
                if (w->kind != VALUE_NUMBER || !(w->as.num.value > 0 && w->as.num.value <= 255)) {
                    snprintf(m, sizeof m, "%s: width %zu is not a number of characters from above 0 to 255, "
                             "the most a column holds", verb, i + 1);
                }
            }
            if (!m[0] && av.as.array.store->count > 16384) {
                snprintf(m, sizeof m, "%s: a sheet has 16384 columns, and %zu widths were given", verb,
                         av.as.array.store->count);
            }
        } else if (freeze) {
            Value *pair[2] = { &av, &bv };
            long *out[2] = { &rows, &cols };
            long most[2] = { 1048575, 16383 };
            for (int k = 0; k < 2 && !m[0]; k++) {
                double d = pair[k]->kind == VALUE_NUMBER ? pair[k]->as.num.value : -1;
                if (d < 0 || d != floor(d) || d > most[k]) {
                    snprintf(m, sizeof m, "%s: the %s to keep in view are a whole number from 0 to %ld", verb,
                             k ? "columns" : "rows", most[k]);
                } else {
                    *out[k] = (long)d;
                }
            }
        } else {
            const char *ref = av.kind == VALUE_STRING ? av.as.string : NULL;
            const char *colon = ref ? strchr(ref, ':') : NULL;
            char a[32] = "", b[32] = "";
            if (colon && (size_t)(colon - ref) < sizeof a && strlen(colon + 1) < sizeof b) {
                memcpy(a, ref, (size_t)(colon - ref));
                snprintf(b, sizeof b, "%s", colon + 1);
            }
            if (ref && !*ref) {
                c0 = -1;   /* "" takes the filter off */
            } else if (!colon || !xlsx_parse_ref(a, &c0, &r0) || !xlsx_parse_ref(b, &c1, &r1)) {
                snprintf(m, sizeof m, "%s: the range is two cells, such as \"A1:F40\" (capital letters), or \"\" "
                         "to take the filter off", verb);
            } else if (c1 < c0 || r1 < r0) {
                snprintf(m, sizeof m, "%s: %s does not run from its top-left cell to its bottom-right", verb, ref);
            } else if (r1 == r0) {
                snprintf(m, sizeof m, "%s: %s is one row, its heading, and filters no rows", verb, ref);
            }
        }
        XlsxWorkbook *wb = m[0] ? NULL : wbv.as.workbook;
        XlsxSheet *sheet = wb ? xlsx_find_sheet(wb, shv.as.string) : NULL;
        if (wb && !sheet) snprintf(m, sizeof m, "xlsx: no such sheet: %s", shv.as.string);
        XlsxPart *sp = sheet && sheet->part ? xlsx_find_part(wb, sheet->part) : NULL;
        if (sheet && !sp) {
            snprintf(m, sizeof m, "%s: sheet %s has no worksheet part (it is a macro or module sheet)", verb,
                     shv.as.string);
        }
        xmlDocPtr doc = sp ? xlsx_parse_part(sp) : NULL;
        xmlNodePtr root = doc ? xmlDocGetRootElement(doc) : NULL;
        if (sp && !root) snprintf(m, sizeof m, "%s: the sheet part is not well-formed XML", verb);
        if (m[0]) {
            if (doc) xmlFreeDoc(doc);
            value_free(wbv); value_free(shv); value_free(av); value_free(bv);
            return xlsx_raise(m);
        }
        char buf[64];
        if (widths) {
            xlsx_ws_remove(root, "cols");
            if (av.as.array.store->count) {
                xmlNodePtr cn = xmlNewDocNode(doc, root->ns, (const xmlChar *)"cols", NULL);
                for (size_t i = 0; i < av.as.array.store->count; i++) {
                    xmlNodePtr col = xmlNewChild(cn, root->ns, (const xmlChar *)"col", NULL);
                    snprintf(buf, sizeof buf, "%zu", i + 1);
                    xmlSetProp(col, (const xmlChar *)"min", (const xmlChar *)buf);
                    xmlSetProp(col, (const xmlChar *)"max", (const xmlChar *)buf);
                    snprintf(buf, sizeof buf, "%.10g", av.as.array.store->items[i].as.num.value);
                    xmlSetProp(col, (const xmlChar *)"width", (const xmlChar *)buf);
                    xmlSetProp(col, (const xmlChar *)"customWidth", (const xmlChar *)"1");
                }
                xlsx_ws_place(root, cn);
            }
        } else if (freeze) {
            xmlNodePtr views = NULL, view = NULL;
            for (xmlNodePtr n = root->children; n; n = n->next) if (xlsx_is(n, "sheetViews")) views = n;
            if (!views) {
                views = xmlNewDocNode(doc, root->ns, (const xmlChar *)"sheetViews", NULL);
                xlsx_ws_place(root, views);
            }
            view = xlsx_nth_child(views, "sheetView", 0);
            if (!view) {
                view = xmlNewChild(views, root->ns, (const xmlChar *)"sheetView", NULL);
                xmlSetProp(view, (const xmlChar *)"workbookViewId", (const xmlChar *)"0");
            }
            /* the old pane goes, and any selection in a pane, which names
             * panes that may no longer exist */
            for (xmlNodePtr c = view->children, next; c; c = next) {
                next = c->next;
                char *pane = xlsx_is(c, "selection") ? xlsx_prop(c, "pane") : NULL;
                if (xlsx_is(c, "pane") || pane) {
                    xmlUnlinkNode(c);
                    xmlFreeNode(c);
                }
                free(pane);
            }
            if (rows || cols) {
                xmlNodePtr pane = xmlNewDocNode(doc, root->ns, (const xmlChar *)"pane", NULL);
                if (cols) {
                    snprintf(buf, sizeof buf, "%ld", cols);
                    xmlSetProp(pane, (const xmlChar *)"xSplit", (const xmlChar *)buf);
                }
                if (rows) {
                    snprintf(buf, sizeof buf, "%ld", rows);
                    xmlSetProp(pane, (const xmlChar *)"ySplit", (const xmlChar *)buf);
                }
                char letters[8];
                xlsx_col_letters(cols, letters);
                snprintf(buf, sizeof buf, "%s%ld", letters, rows + 1);
                xmlSetProp(pane, (const xmlChar *)"topLeftCell", (const xmlChar *)buf);
                xmlSetProp(pane, (const xmlChar *)"activePane",
                           (const xmlChar *)(rows && cols ? "bottomRight" : rows ? "bottomLeft" : "topRight"));
                xmlSetProp(pane, (const xmlChar *)"state", (const xmlChar *)"frozen");
                /* a pane comes first in a sheetView */
                if (view->children) xmlAddPrevSibling(view->children, pane);
                else xmlAddChild(view, pane);
            }
        } else {
            xlsx_ws_remove(root, "autoFilter");
            if (c0 >= 0) {
                xmlNodePtr af = xmlNewDocNode(doc, root->ns, (const xmlChar *)"autoFilter", NULL);
                xmlSetProp(af, (const xmlChar *)"ref", (const xmlChar *)av.as.string);
                xlsx_ws_place(root, af);
            }
        }
        xmlChar *dumped = NULL;
        int dn = 0;
        xmlDocDumpMemory(doc, &dumped, &dn);
        xmlFreeDoc(doc);
        if (dumped) {
            xlsx_part_replace(sp, (const char *)dumped, (size_t)dn);
            xmlFree(dumped);
        }
        if (!widths && !freeze) {
            /* Excel keeps a filter's range as the sheet's hidden name
             * _xlnm._FilterDatabase too, and writes both */
            long index = (long)(sheet - wb->sheets);
            char text[600] = "";
            if (c0 >= 0) {
                char l0[8], l1[8], qn[300];
                size_t q = 0;
                for (const char *p = shv.as.string; *p && q + 2 < sizeof qn; p++) {
                    if (*p == '\'') qn[q++] = '\'';
                    qn[q++] = *p;
                }
                qn[q] = '\0';
                xlsx_col_letters(c0, l0);
                xlsx_col_letters(c1, l1);
                snprintf(text, sizeof text, "'%s'!$%s$%ld:$%s$%ld", qn, l0, r0, l1, r1);
            }
            if (!xlsx_set_sheet_name(wb, "_xlnm._FilterDatabase", index, text[0] ? text : NULL, 1)) {
                value_free(wbv); value_free(shv); value_free(av); value_free(bv);
                snprintf(m, sizeof m, "%s: the workbook part is not well-formed XML", verb);
                return xlsx_raise(m);
            }
        }
        value_free(wbv); value_free(shv); value_free(av); value_free(bv);
        return value_bool(1);
    }

    /* Write the workbook out. Untouched parts are emitted from the bytes they
     * were read as — that is the round-trip guarantee (§13.A). */
    if (CALL_IS(expr, save)) {
        if (expr->as.call.args.count != 2) {
            return xlsx_raise("xlsx.save expects two arguments (workbook, path)");
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        Value pathv = eval_expr(expr->as.call.args.items[1]);
        if (wbv.kind != VALUE_WORKBOOK ||
            (pathv.kind != VALUE_STRING && pathv.kind != VALUE_FILE)) {
            value_free(wbv);
            value_free(pathv);
            return xlsx_raise("xlsx.save expects a workbook and a path");
        }
        const char *path = pathv.kind == VALUE_FILE ? pathv.as.file_path : pathv.as.string;
        size_t len = 0;
        unsigned char *bytes = xlsx_write_container(wbv.as.workbook, &len);
        if (!bytes) {
            value_free(wbv);
            value_free(pathv);
            return xlsx_raise("xlsx.save: could not compress the container");
        }
        FILE *f = fopen(path, "wb");
        if (!f) {
            free(bytes);
            char message[512];
            snprintf(message, sizeof message, "xlsx.save: cannot write %s", path);
            value_free(wbv);
            value_free(pathv);
            return xlsx_raise(message);
        }
        size_t put = fwrite(bytes, 1, len, f);
        int closed = fclose(f);
        free(bytes);
        value_free(wbv);
        value_free(pathv);
        if (put != len || closed != 0) {
            return xlsx_raise("xlsx.save: short write");
        }
        return value_number_exact((long long)len);
    }

    /* Evaluate one cell's formula against the sheet's cached values. */
    /* xlsx.to_sql(formula, mapping) -> { ok, sql, reason }
     *
     * The §7 compiler. `mapping` maps a column LETTER to a SQL column name,
     * and may additionally map a full reference to a constant value, which is
     * how a `$F$1` factor cell is folded in.
     *
     * Returns a RECORD rather than raising, because a refusal is the expected
     * outcome for a large share of real formulas and the caller must be able
     * to inspect the reason and move on. */
    /* xlsx.apply(formula, mapping, frame) -> an array, one value per row.
     *
     * §7's OTHER compile target: the in-memory one. Where to_sql hands the work
     * to a database, this runs the formula down a frame's columns in a single
     * pass and returns the result column, ready to be attached with
     * frame.with_column.
     *
     * WHAT THIS IS AND IS NOT, stated plainly. It is ONE call that produces a
     * whole column, with no workbook, no sheet snapshot and no per-cell
     * dispatch from gBASIC. It is NOT a compiled expression: the formula is
     * re-lexed per row, because the evaluator has no retained AST yet (the note
     * on xlsx_primary already flags that as the front half of future work).
     * The measured win is against the alternative a caller would otherwise
     * write -- a gBASIC loop calling xlsx.evaluate per row -- and the test
     * measures it rather than asserting it. */
    /* xlsx.grid(wb, sheet) -> { rownos, rcols, rvals, rkinds }
     *
     * The same cells as xlsx.cells, COLUMN-ORIENTED instead of one record per
     * cell -- per row: the column numbers, the values, and the kinds, as three
     * parallel arrays.
     *
     * WHY IT EXISTS. xlsx.cells builds a five-field record for every cell, and
     * measured on a real corpus workbook that costs about 2.5 KB per cell:
     * 192 MB of resident memory for 78,124 cells in a 648 KB file. The records
     * are convenient for reading a handful of cells and ruinous for reading a
     * sheet, which is exactly what L2 does. Three arrays per row hold the same
     * information with one allocation per row instead of five per cell.
     *
     * xlsx.cells is unchanged and remains the right call for looking at a few
     * cells with their style and formula. */
    if (CALL_IS(expr, grid)) {
        if (expr->as.call.args.count != 2) {
            return xlsx_raise("xlsx.grid expects two arguments (workbook, sheet)");
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        Value shv = eval_expr(expr->as.call.args.items[1]);
        if (wbv.kind != VALUE_WORKBOOK || shv.kind != VALUE_STRING) {
            value_free(wbv); value_free(shv);
            return xlsx_raise("xlsx.grid expects a workbook and a sheet name");
        }
        XlsxWorkbook *wb = wbv.as.workbook;
        XlsxSheet *sheet = xlsx_find_sheet(wb, shv.as.string);
        if (!sheet) {
            char message[256];
            snprintf(message, sizeof message, "xlsx: no such sheet: %s", shv.as.string);
            value_free(wbv); value_free(shv);
            return xlsx_raise(message);
        }
        XlsxSnap snap;
        memset(&snap, 0, sizeof snap);
        /* A partless (macro) sheet snapshots as empty, which is what it is. */
        xlsx_snapshot(wb, shv.as.string, &snap);

        /* The snapshot is in document order, so rows are already grouped. */
        Value *rownos = NULL, *rcols = NULL, *rvals = NULL, *rkinds = NULL;
        size_t nrows = 0, rcap = 0;
        size_t i = 0;
        while (i < snap.count) {
            long row = snap.cells[i].row;
            size_t j = i;
            while (j < snap.count && snap.cells[j].row == row) j++;
            size_t width = j - i;
            Value *cols = malloc(width ? width * sizeof(Value) : 1);
            Value *vals = malloc(width ? width * sizeof(Value) : 1);
            Value *kinds = malloc(width ? width * sizeof(Value) : 1);
            if (!cols || !vals || !kinds) abort();
            for (size_t k = 0; k < width; k++) {
                const XlsxSnapCell *c = &snap.cells[i + k];
                cols[k] = value_number_exact((long long)c->col);
                switch (c->kind) {
                case XV_NUM: {
                    /* typed by the cell's number format, as a cell record is */
                    long fid = 0;
                    const char *tk = NULL;
                    XlsxFmtClass cls = xlsx_classify_format(xlsx_style_format(wb, c->style, &fid));
                    if (xlsx_typed_value(wb, c->num, cls, &vals[k], &tk)) {
                        kinds[k] = value_string(tk);
                    } else {
                        vals[k] = xlsx_num(c->num);
                        kinds[k] = value_string("number");
                    }
                    break;
                }
                case XV_BOOL: vals[k] = value_bool((int)c->num); kinds[k] = value_string("boolean"); break;
                case XV_STR:  vals[k] = value_string(c->str ? c->str : ""); kinds[k] = value_string("text"); break;
                case XV_ERR:  vals[k] = value_string(c->str ? c->str : "#ERROR"); kinds[k] = value_string("error"); break;
                default:      vals[k] = value_unknown(); kinds[k] = value_string("blank"); break;
                }
            }
            if (nrows == rcap) {
                rcap = rcap ? rcap * 2 : 64;
                Value *a = realloc(rownos, rcap * sizeof(Value));
                Value *b = realloc(rcols, rcap * sizeof(Value));
                Value *c2 = realloc(rvals, rcap * sizeof(Value));
                Value *d = realloc(rkinds, rcap * sizeof(Value));
                if (!a || !b || !c2 || !d) abort();
                rownos = a; rcols = b; rvals = c2; rkinds = d;
            }
            rownos[nrows] = value_number_exact((long long)row);
            rcols[nrows] = value_array(cols, width);
            rvals[nrows] = value_array(vals, width);
            rkinds[nrows] = value_array(kinds, width);
            nrows++;
            i = j;
        }

        long min_r = 0, max_r = 0, min_c = 0, max_c = 0;
        for (size_t k = 0; k < snap.count; k++) {
            if (k == 0) {
                min_r = max_r = snap.cells[k].row;
                min_c = max_c = snap.cells[k].col;
            } else {
                if (snap.cells[k].row < min_r) min_r = snap.cells[k].row;
                if (snap.cells[k].row > max_r) max_r = snap.cells[k].row;
                if (snap.cells[k].col < min_c) min_c = snap.cells[k].col;
                if (snap.cells[k].col > max_c) max_c = snap.cells[k].col;
            }
        }
        int any = snap.count != 0;
        /* the merge ranges, as rows and columns (0-based columns, as cells) */
        Value merges = value_array(NULL, 0);
        for (size_t mi = 0; mi < snap.nmerges; mi++) {
            long *q = &snap.merges[mi * 4];
            Value m = value_record(NULL, 0);
            record_set(&m, "first_row", value_number_exact(q[0]));
            record_set(&m, "first_col", value_number_exact(q[1]));
            record_set(&m, "last_row", value_number_exact(q[2]));
            record_set(&m, "last_col", value_number_exact(q[3]));
            Value ignored = append_to_array_ref(&merges, m, 0);
            value_free(ignored);
        }
        xlsx_snap_free(&snap);

        RecordField *fields = calloc(11, sizeof(RecordField));
        if (!fields) abort();
        fields[0].name = field_name_new("sheet");
        fields[0].value = cell_alloc(); *fields[0].value = value_string(shv.as.string);
        fields[1].name = field_name_new("rownos");
        fields[1].value = cell_alloc(); *fields[1].value = value_array(rownos, nrows);
        fields[2].name = field_name_new("rcols");
        fields[2].value = cell_alloc(); *fields[2].value = value_array(rcols, nrows);
        fields[3].name = field_name_new("rvals");
        fields[3].value = cell_alloc(); *fields[3].value = value_array(rvals, nrows);
        fields[4].name = field_name_new("rkinds");
        fields[4].value = cell_alloc(); *fields[4].value = value_array(rkinds, nrows);
        fields[5].name = field_name_new("first_row");
        fields[5].value = cell_alloc(); *fields[5].value = value_number_exact((long long)min_r);
        fields[6].name = field_name_new("last_row");
        fields[6].value = cell_alloc(); *fields[6].value = value_number_exact((long long)max_r);
        fields[7].name = field_name_new("first_col");
        fields[7].value = cell_alloc(); *fields[7].value = value_number_exact((long long)min_c);
        fields[8].name = field_name_new("last_col");
        fields[8].value = cell_alloc(); *fields[8].value = value_number_exact((long long)max_c);
        fields[9].name = field_name_new("any");
        fields[9].value = cell_alloc(); *fields[9].value = value_bool(any);
        fields[10].name = field_name_new("merges");
        fields[10].value = cell_alloc(); *fields[10].value = merges;
        value_free(wbv); value_free(shv);
        return value_record(fields, 11);
    }

    if (CALL_IS(expr, apply)) {
        if (expr->as.call.args.count != 3) {
            return xlsx_raise("xlsx.apply expects three arguments (formula, mapping, frame)");
        }
        Value fv = eval_expr(expr->as.call.args.items[0]);
        Value mv = eval_expr(expr->as.call.args.items[1]);
        Value dv = eval_expr(expr->as.call.args.items[2]);
        if (fv.kind != VALUE_STRING || mv.kind != VALUE_RECORD || dv.kind != VALUE_RECORD) {
            value_free(fv); value_free(mv); value_free(dv);
            return xlsx_raise("xlsx.apply expects a formula string, a mapping record and a frame");
        }
        /* Row count comes from the first MAPPED column that the frame actually
         * has, so a mapping naming a column the frame lacks fails loudly on the
         * first reference rather than silently producing zero rows. */
        size_t rows = 0;
        int found_any = 0;
        for (size_t i = 0; i < mv.as.record.count; i++) {
            const Value *nm = mv.as.record.fields[i].value;
            if (!nm || nm->kind != VALUE_STRING) continue;
            const Value *colv = xsql_lookup(&dv, nm->as.string);
            if (colv && colv->kind == VALUE_ARRAY && colv->as.array.store) {
                rows = colv->as.array.store->count;
                found_any = 1;
                break;
            }
        }
        if (!found_any) {
            value_free(fv); value_free(mv); value_free(dv);
            return xlsx_raise("xlsx.apply: the mapping names no column present in the frame");
        }

        const char *src = fv.as.string;
        while (*src == '=' || *src == ' ') src++;

        Value *items = rows ? calloc(rows, sizeof(Value)) : NULL;
        for (size_t r = 0; r < rows; r++) {
            XlsxEval ev;
            memset(&ev, 0, sizeof ev);
            ev.fr = &dv;
            ev.colmap = &mv;
            ev.row_index = (long)r;
            ev.lx.p = src;
            ev.lx.bad = 0;
            xlsx_lex_next(&ev.lx);
            XlsxVal v = xlsx_expr(&ev);
            if (v.kind == XV_EMPTY) { xv_free(v); v = xv_num(0); }
            items[r] = xlsx_val_to_gbasic(v);
            xv_free(v);
        }
        value_free(fv); value_free(mv); value_free(dv);
        return value_array(items, rows);
    }

    if (CALL_IS(expr, to_sql)) {
        if (expr->as.call.args.count != 2) {
            return xlsx_raise("xlsx.to_sql expects two arguments (formula, mapping)");
        }
        Value fv = eval_expr(expr->as.call.args.items[0]);
        Value mv = eval_expr(expr->as.call.args.items[1]);
        if (fv.kind != VALUE_STRING || mv.kind != VALUE_RECORD) {
            value_free(fv); value_free(mv);
            return xlsx_raise("xlsx.to_sql expects a formula string and a mapping record");
        }
        XlsxSql g;
        memset(&g, 0, sizeof g);
        g.mapping = mv;
        g.cap = 256;
        g.out = malloc(g.cap);
        if (!g.out) abort();
        g.out[0] = '\0';
        const char *src = fv.as.string;
        while (*src == '=' || *src == ' ') src++;   /* a stored formula has no '=', a typed one might */
        /* `_row`, when given, pins the row the formula is written on, so a
         * reference to a FIXED cell above the data (B1 in a formula on row 2)
         * is caught instead of silently compiling to this row's B. Without it
         * the compiler can only require every reference to agree with the
         * first one it sees. */
        const Value *pin = xsql_lookup(&mv, "_row");
        if (pin && pin->kind == VALUE_NUMBER) {
            g.row = (long)pin->as.num.value;
            g.have_row = 1;
        }
        g.lx.p = src;
        g.lx.bad = 0;
        xlsx_lex_next(&g.lx);
        xsql_expr(&g);
        if (!g.failed && g.lx.cur.kind != XT_END) {
            snprintf(g.reason, sizeof g.reason, "trailing input after a complete expression");
            g.failed = 1;
        }
        if (!g.failed && g.lx.bad) {
            snprintf(g.reason, sizeof g.reason, "the formula could not be tokenised");
            g.failed = 1;
        }

        RecordField *fields = calloc(3, sizeof(RecordField));
        if (!fields) abort();
        fields[0].name = field_name_new("ok");
        fields[0].value = cell_alloc(); *fields[0].value = value_bool(!g.failed);
        fields[1].name = field_name_new("sql");
        fields[1].value = cell_alloc(); *fields[1].value = value_string(g.failed ? "" : g.out);
        fields[2].name = field_name_new("reason");
        fields[2].value = cell_alloc(); *fields[2].value = value_string(g.failed ? g.reason : "");
        free(g.out);
        value_free(fv); value_free(mv);
        return value_record(fields, 3);
    }

    if (CALL_IS(expr, evaluate)) {
        if (expr->as.call.args.count != 3) {
            return xlsx_raise("xlsx.evaluate expects three arguments (workbook, sheet, ref)");
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        Value shv = eval_expr(expr->as.call.args.items[1]);
        Value refv = eval_expr(expr->as.call.args.items[2]);
        if (wbv.kind != VALUE_WORKBOOK || shv.kind != VALUE_STRING || refv.kind != VALUE_STRING) {
            value_free(wbv); value_free(shv); value_free(refv);
            return xlsx_raise("xlsx.evaluate expects a workbook, a sheet name and a ref");
        }
        XlsxSnap snap;
        XlsxSheetPool pool = {NULL, 0};
        if (!xlsx_snapshot(wbv.as.workbook, shv.as.string, &snap)) {
            char message[256];
            snprintf(message, sizeof message, "xlsx: no such sheet: %s", shv.as.string);
            value_free(wbv); value_free(shv); value_free(refv);
            return xlsx_raise(message);
        }
        long col = 0, row = 0;
        Value out = value_unknown();
        if (xlsx_parse_ref(refv.as.string, &col, &row)) {
            const XlsxSnapCell *c = xlsx_snap_at(&snap, row, col);
            if (c && c->formula && c->array_formula) {
                out = value_string("(not evaluated: array formula)");
            } else if (c && c->formula) {
                int unsup = 0;
                char un[64] = "";
                XlsxVal v = xlsx_eval_formula_in(wbv.as.workbook, &snap, shv.as.string, &pool,
                                                 c->formula, row, col, &unsup, un, sizeof un);
                out = xlsx_val_to_gbasic(v);
                xv_free(v);
            } else if (c) {
                /* Not a formula: the literal is its own value. */
                switch (c->kind) {
                case XV_NUM: out = xlsx_num(c->num); break;
                case XV_BOOL: out = value_bool((int)c->num); break;
                case XV_STR: out = value_string(c->str ? c->str : ""); break;
                case XV_ERR: out = value_string(c->str ? c->str : "#ERROR"); break;
                default: break;
                }
            }
        }
        xlsx_pool_free(&pool);
        xlsx_snap_free(&snap);
        value_free(wbv); value_free(shv); value_free(refv);
        return out;
    }

    /* THE ORACLE. Evaluate every formula on a sheet and compare against the
     * value Excel cached for it.
     *
     * No dependency graph is needed: each input cell already carries a cached
     * value, so every formula is checkable in isolation. The graph is only
     * required once something CHANGES.
     *
     * Volatile functions are reported separately rather than counted as
     * agreements or failures — their cached value dates from whenever the
     * workbook last calculated, so comparing against it is meaningless. */
    if (CALL_IS(expr, check)) {
        if (expr->as.call.args.count != 2) {
            return xlsx_raise("xlsx.check expects two arguments (workbook, sheet)");
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        Value shv = eval_expr(expr->as.call.args.items[1]);
        if (wbv.kind != VALUE_WORKBOOK || shv.kind != VALUE_STRING) {
            value_free(wbv); value_free(shv);
            return xlsx_raise("xlsx.check expects a workbook and a sheet name");
        }
        XlsxSnap snap;
        XlsxSheetPool pool = {NULL, 0};
        if (!xlsx_snapshot(wbv.as.workbook, shv.as.string, &snap)) {
            char message[256];
            snprintf(message, sizeof message, "xlsx: no such sheet: %s", shv.as.string);
            value_free(wbv); value_free(shv);
            return xlsx_raise(message);
        }

        long agree = 0, disagree = 0, volatile_n = 0, unsupported_n = 0;
        Value *rows = NULL;
        size_t rn = 0, rcap = 0;

        for (size_t i = 0; i < snap.count; i++) {
            const XlsxSnapCell *c = &snap.cells[i];
            if (!c->formula) continue;

            /* Volatility is decided BEFORE evaluating, and a volatile cell is
             * then not evaluated at all.
             *
             * Not an optimisation -- a correctness property of this call's
             * output. Once NOW() actually returns the clock, reporting its
             * computed value makes `check`'s result differ on every run, so any
             * golden written over a sheet containing NOW is broken by design --
             * ours was, and so would every user's be. Since the comparison is
             * meaningless anyway (the cached value dates from whenever Excel
             * last calculated), the honest report is that the cell was skipped,
             * not a number that invites exactly the comparison this refuses to
             * make. */
            int is_vol = 0;
            for (const char *q = c->formula; *q; q++) {
                if (isalpha((unsigned char)*q)) {
                    char word[32];
                    size_t w = 0;
                    while (*q && isalpha((unsigned char)*q) && w < sizeof word - 1) word[w++] = (char)toupper((unsigned char)*q++);
                    word[w] = '\0';
                    if (xlsx_is_volatile(word)) { is_vol = 1; break; }
                    if (!*q) break;
                }
            }

            int unsup = 0;
            char un[64] = "";
            XlsxVal got;
            if (is_vol) {
                got = xv_str("(not evaluated: volatile)");
            } else if (c->array_formula) {
                /* Scalar evaluation of a CSE formula yields a plausible wrong
                 * number, so it is refused BY NAME rather than judged. */
                unsup = 1;
                snprintf(un, sizeof un, "array formula");
                got = xv_str("(not evaluated: array formula)");
            } else {
                got = xlsx_eval_formula_in(wbv.as.workbook, &snap, shv.as.string, &pool,
                                           c->formula, c->row, c->col, &unsup, un, sizeof un);
            }

            const char *verdict;
            if (is_vol) { verdict = "volatile"; volatile_n++; }
            else if (unsup) { verdict = "unsupported"; unsupported_n++; }
            else {
                int same = 0;
                if (got.kind == XV_NUM && c->kind == XV_NUM) {
                    /* Compare with a relative tolerance: the cached value is a
                     * decimal rendering of a binary double, so exact equality
                     * would report spurious disagreements on ordinary
                     * arithmetic. */
                    double a2 = got.num, b2 = c->num;
                    double scale = fabs(a2) > fabs(b2) ? fabs(a2) : fabs(b2);
                    /* Relative OR absolute. A purely relative tolerance is
                     * meaningless against zero: comparing our -1.16e-10 to a
                     * cached 0 gives scale = 1.16e-10 and a tolerance of
                     * 1.16e-19, which nothing can meet, so every near-zero
                     * residue was reported as a disagreement however close it
                     * actually was. `W38-X38` on two equal-looking values is
                     * the archetype -- Excel stores 0, IEEE subtraction leaves
                     * a picogram of dust, and the two are not in disagreement
                     * about anything a spreadsheet means. */
                    same = fabs(a2 - b2) <= (scale > 0 ? scale * 1e-9 : 0.0) ||
                           fabs(a2 - b2) <= 1e-9;
                } else if (got.kind == XV_BOOL && c->kind == XV_BOOL) {
                    same = ((int)got.num != 0) == ((int)c->num != 0);
                } else if (got.kind == XV_STR && c->kind == XV_STR) {
                    same = strcmp(got.str ? got.str : "", c->str ? c->str : "") == 0;
                } else if (got.kind == XV_ERR && c->kind == XV_ERR) {
                    same = strcmp(got.str ? got.str : "", c->str ? c->str : "") == 0;
                }
                verdict = same ? "agree" : "disagree";
                if (same) agree++; else disagree++;
            }

            if (strcmp(verdict, "agree") != 0) {
                char refbuf[32];
                long cc = c->col + 1;
                char colname[8];
                size_t cl = 0;
                while (cc > 0 && cl < sizeof colname - 1) {
                    long rem = (cc - 1) % 26;
                    colname[cl++] = (char)('A' + rem);
                    cc = (cc - 1) / 26;
                }
                colname[cl] = '\0';
                for (size_t x = 0; x < cl / 2; x++) {
                    char t = colname[x]; colname[x] = colname[cl - 1 - x]; colname[cl - 1 - x] = t;
                }
                snprintf(refbuf, sizeof refbuf, "%s%ld", colname, c->row);

                char gotbuf[256], wantbuf[256];
                XlsxVal cached = xv_empty();
                switch (c->kind) {
                case XV_NUM: cached = xv_num(c->num); break;
                case XV_BOOL: cached = xv_bool((int)c->num); break;
                case XV_STR: cached = xv_str(c->str ? c->str : ""); break;
                case XV_ERR: cached = xv_err(c->str ? c->str : "#ERROR"); break;
                default: break;
                }
                xlsx_to_text(got, gotbuf, sizeof gotbuf);
                xlsx_to_text(cached, wantbuf, sizeof wantbuf);
                xv_free(cached);

                /* `blocked_by` names the function that made this cell
                 * unsupported, empty for every other verdict. The evaluator
                 * already knew it -- it fills `un` -- but until 2026-08-15 the
                 * note did not carry it, so a corpus scan could count 3.4M
                 * unsupported cells and not say what they were waiting on. That
                 * left the only way to rank the remaining work as counting
                 * `NAME(` tokens in the formula text, which is the method
                 * SS13.J showed to be structurally blind: a formula usually
                 * contains several functions and only one of them is the one
                 * being refused. Reported here, the oracle ranks its own
                 * roadmap. */
                RecordField *fields = calloc(6, sizeof(RecordField));
                if (!fields) abort();
                fields[0].name = field_name_new("ref");
                fields[0].value = cell_alloc(); *fields[0].value = value_string(refbuf);
                fields[1].name = field_name_new("verdict");
                fields[1].value = cell_alloc(); *fields[1].value = value_string(verdict);
                fields[2].name = field_name_new("formula");
                fields[2].value = cell_alloc(); *fields[2].value = value_string(c->formula);
                fields[3].name = field_name_new("computed");
                fields[3].value = cell_alloc(); *fields[3].value = value_string(gotbuf);
                fields[4].name = field_name_new("cached");
                fields[4].value = cell_alloc(); *fields[4].value = value_string(wantbuf);
                fields[5].name = field_name_new("blocked_by");
                fields[5].value = cell_alloc(); *fields[5].value = value_string(unsup ? un : "");
                if (rn == rcap) {
                    rcap = rcap ? rcap * 2 : 8;
                    Value *g = realloc(rows, rcap * sizeof(Value));
                    if (!g) abort();
                    rows = g;
                }
                rows[rn++] = value_record(fields, 6);
            }
            xv_free(got);
        }

        xlsx_pool_free(&pool);
        xlsx_snap_free(&snap);
        value_free(wbv); value_free(shv);

        RecordField *fields = calloc(5, sizeof(RecordField));
        if (!fields) abort();
        fields[0].name = field_name_new("agree");
        fields[0].value = cell_alloc(); *fields[0].value = value_number_exact((long long)agree);
        fields[1].name = field_name_new("disagree");
        fields[1].value = cell_alloc(); *fields[1].value = value_number_exact((long long)disagree);
        fields[2].name = field_name_new("volatile_skipped");
        fields[2].value = cell_alloc(); *fields[2].value = value_number_exact((long long)volatile_n);
        fields[3].name = field_name_new("unsupported");
        fields[3].value = cell_alloc(); *fields[3].value = value_number_exact((long long)unsupported_n);
        fields[4].name = field_name_new("notes");
        fields[4].value = cell_alloc(); *fields[4].value = value_array(rows, rn);
        return value_record(fields, 5);
    }

    /* Recalculate a sheet in dependency order and persist the new cached
     * values, so a subsequent xlsx.save writes a workbook Excel will agree
     * with.
     *
     * Order is computed, not assumed: a formula in row 2 may depend on one in
     * row 40, so evaluating in sheet order would feed it a stale input and
     * produce a confidently wrong number. */
    /* WORKBOOK-WIDE recalculation: xlsx.recalc(wb) with no sheet. Ordering runs
     * ACROSS sheets, which the one-sheet form cannot do -- see the XlsxBook
     * comment for why the one-sheet form became a trap once cross-sheet
     * references worked. */
    if (CALL_IS(expr, recalc) && expr->as.call.args.count == 1) {
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        if (wbv.kind != VALUE_WORKBOOK) {
            value_free(wbv);
            return xlsx_raise("xlsx.recalc expects a workbook");
        }
        XlsxWorkbook *wb = wbv.as.workbook;
        XlsxSheetPool pool = {NULL, 0};
        XlsxBook bk;
        memset(&bk, 0, sizeof bk);

        /* Snapshot every sheet that has a part. A macro/module sheet has none
         * and simply contributes no cells. */
        for (size_t i = 0; i < wb->sheet_count; i++) {
            if (!wb->sheets[i].part) continue;
            XlsxSheetCache *g = realloc(pool.items, (pool.count + 1) * sizeof *g);
            if (!g) abort();
            pool.items = g;
            XlsxSheetCache *slot = &pool.items[pool.count++];
            slot->name = copy_string(wb->sheets[i].name);
            slot->snap = calloc(1, sizeof *slot->snap);
            if (!slot->snap) abort();
            slot->ok = xlsx_snapshot(wb, wb->sheets[i].name, slot->snap);
        }
        bk.sheet_count = pool.count;
        bk.snaps = calloc(bk.sheet_count ? bk.sheet_count : 1, sizeof *bk.snaps);
        bk.names = calloc(bk.sheet_count ? bk.sheet_count : 1, sizeof *bk.names);
        bk.base  = calloc(bk.sheet_count + 1, sizeof *bk.base);
        if (!bk.snaps || !bk.names || !bk.base) abort();
        for (size_t i = 0; i < bk.sheet_count; i++) {
            bk.snaps[i] = pool.items[i].ok ? pool.items[i].snap : NULL;
            bk.names[i] = pool.items[i].name;
            bk.base[i] = bk.node_count;
            bk.node_count += bk.snaps[i] ? bk.snaps[i]->count : 0;
        }
        bk.base[bk.sheet_count] = bk.node_count;

        size_t N = bk.node_count ? bk.node_count : 1;
        int *state = calloc(N, sizeof *state);
        int *circ = calloc(N, sizeof *circ);
        size_t *order = calloc(N, sizeof *order);
        if (!state || !circ || !order) abort();
        size_t on = 0;

        /* Iterative depth-first post-order. Each frame remembers how far
         * through its dependency list it has got, so a node is emitted only
         * after everything it reads. */
        typedef struct { size_t node; size_t *deps; size_t dn, di; } Frame;
        Frame *stk = NULL;
        size_t sn = 0, scap = 0;
        for (size_t start = 0; start < bk.node_count; start++) {
            if (state[start]) continue;
            long ssi = 0;
            while ((size_t)ssi + 1 < bk.sheet_count + 1 && bk.base[ssi + 1] <= start) ssi++;
            const XlsxSnap *ss = bk.snaps[ssi];
            if (!ss || !ss->cells[start - bk.base[ssi]].formula) { state[start] = 2; continue; }

            if (sn == scap) {
                scap = scap ? scap * 2 : 64;
                Frame *g = realloc(stk, scap * sizeof *g);
                if (!g) abort();
                stk = g;
            }
            stk[sn].node = start; stk[sn].deps = NULL; stk[sn].dn = 0; stk[sn].di = 0;
            sn++;
            state[start] = 1;

            while (sn) {
                Frame *f = &stk[sn - 1];
                if (!f->deps && f->dn == 0 && f->di == 0) {
                    long si = 0;
                    while ((size_t)si + 1 < bk.sheet_count + 1 && bk.base[si + 1] <= f->node) si++;
                    const XlsxSnap *s = bk.snaps[si];
                    const XlsxSnapCell *c = &s->cells[f->node - bk.base[si]];
                    XlsxRefRect *rects = NULL;
                    size_t rn = 0;
                    /* bk skips part-less (macro) sheets, so its index is not
                     * the workbook's; local-name scope needs the real one. */
                    if (c->formula) xlsx_formula_rects(wb, xlsx_sheet_index(wb, bk.names[si]),
                                                       c->formula, &rects, &rn);
                    size_t dcap = 0;
                    for (size_t k = 0; k < rn; k++) {
                        if (rects[k].external) continue;
                        long tsi = xlsx_book_sheet(&bk, rects[k].sheet, si);
                        xlsx_book_deps(&bk, tsi, &rects[k], &f->deps, &f->dn, &dcap);
                    }
                    free(rects);
                    if (!f->deps) f->deps = calloc(1, sizeof *f->deps);   /* mark visited */
                }
                if (f->di < f->dn) {
                    size_t d = f->deps[f->di++];
                    if (d == f->node) { circ[f->node] = 1; continue; }
                    if (state[d] == 1) { circ[f->node] = 1; circ[d] = 1; continue; }
                    if (state[d] == 2) { if (circ[d]) circ[f->node] = 1; continue; }
                    if (sn == scap) {
                        scap = scap ? scap * 2 : 64;
                        Frame *g = realloc(stk, scap * sizeof *g);
                        if (!g) abort();
                        stk = g;
                        f = &stk[sn - 1];
                    }
                    stk[sn].node = d; stk[sn].deps = NULL; stk[sn].dn = 0; stk[sn].di = 0;
                    sn++;
                    state[d] = 1;
                    continue;
                }
                state[f->node] = 2;
                order[on++] = f->node;
                free(f->deps);
                sn--;
                if (sn && circ[f->node]) {
                    /* Circularity propagates to whatever depends on it. */
                    circ[stk[sn - 1].node] |= circ[f->node];
                }
            }
        }
        free(stk);

        long evaluated = 0, changed = 0, circular = 0, unsupported_n = 0;
        int *dirty = calloc(bk.sheet_count ? bk.sheet_count : 1, sizeof *dirty);
        if (!dirty) abort();
        for (size_t k = 0; k < on; k++) {
            size_t node = order[k];
            long si = 0;
            while ((size_t)si + 1 < bk.sheet_count + 1 && bk.base[si + 1] <= node) si++;
            XlsxSnap *s = bk.snaps[si];
            if (!s) continue;
            XlsxSnapCell *c = &s->cells[node - bk.base[si]];
            if (!c->formula) continue;
            if (circ[node]) { circular++; continue; }
            /* An array formula is refused, and its CACHED value is left alone
             * -- writing back a scalar mis-evaluation would corrupt it, the
             * same hazard the shared-formula work measured at 171 cells. */
            if (c->array_formula) { unsupported_n++; continue; }
            int unsup = 0;
            char un[64] = "";
            XlsxVal v = xlsx_eval_formula_in(wb, s, bk.names[si], &pool,
                                             c->formula, c->row, c->col, &unsup, un, sizeof un);
            evaluated++;
            if (unsup) { unsupported_n++; xv_free(v); continue; }
            int differs = 0;
            if (v.kind != c->kind) differs = 1;
            else if (v.kind == XV_NUM && xlsx_num_differs(v.num, c->num)) differs = 1;
            else if (v.kind == XV_BOOL && ((int)v.num != 0) != ((int)c->num != 0)) differs = 1;
            else if ((v.kind == XV_STR || v.kind == XV_ERR) &&
                     strcmp(v.str ? v.str : "", c->str ? c->str : "") != 0) differs = 1;
            if (differs) {
                changed++;
                dirty[si] = 1;
                free(c->str);
                c->str = NULL;
                c->kind = v.kind;
                c->num = v.num;
                if (v.str) c->str = copy_string(v.str);
            }
            xv_free(v);
        }

        for (size_t i = 0; i < bk.sheet_count; i++) {
            if (!dirty[i] || !bk.snaps[i]) continue;
            xlsx_writeback_sheet(wb, bk.names[i], bk.snaps[i]);
        }

        free(dirty); free(state); free(circ); free(order);
        free(bk.snaps); free(bk.names); free(bk.base);
        xlsx_pool_free(&pool);
        value_free(wbv);

        RecordField *fields = calloc(4, sizeof(RecordField));
        if (!fields) abort();
        fields[0].name = field_name_new("evaluated");
        fields[0].value = cell_alloc(); *fields[0].value = value_number_exact((long long)evaluated);
        fields[1].name = field_name_new("changed");
        fields[1].value = cell_alloc(); *fields[1].value = value_number_exact((long long)changed);
        fields[2].name = field_name_new("circular");
        fields[2].value = cell_alloc(); *fields[2].value = value_number_exact((long long)circular);
        fields[3].name = field_name_new("unsupported");
        fields[3].value = cell_alloc(); *fields[3].value = value_number_exact((long long)unsupported_n);
        return value_record(fields, 4);
    }

    if (CALL_IS(expr, recalc)) {
        if (expr->as.call.args.count != 2) {
            return xlsx_raise("xlsx.recalc expects a workbook, and optionally a sheet");
        }
        Value wbv = eval_expr(expr->as.call.args.items[0]);
        Value shv = eval_expr(expr->as.call.args.items[1]);
        if (wbv.kind != VALUE_WORKBOOK || shv.kind != VALUE_STRING) {
            value_free(wbv); value_free(shv);
            return xlsx_raise("xlsx.recalc expects a workbook and a sheet name");
        }
        XlsxWorkbook *wb = wbv.as.workbook;
        XlsxSnap snap;
        XlsxSheetPool pool = {NULL, 0};
        if (!xlsx_snapshot(wb, shv.as.string, &snap)) {
            char message[256];
            snprintf(message, sizeof message, "xlsx: no such sheet: %s", shv.as.string);
            value_free(wbv); value_free(shv);
            return xlsx_raise(message);
        }

        int *state = calloc(snap.count ? snap.count : 1, sizeof(int));
        int *circ = calloc(snap.count ? snap.count : 1, sizeof(int));
        size_t *order = calloc(snap.count ? snap.count : 1, sizeof(size_t));
        if (!state || !circ || !order) abort();
        size_t on = 0;
        for (size_t i = 0; i < snap.count; i++) {
            if (snap.cells[i].formula) {
                xlsx_topo_visit(wb, xlsx_sheet_index(wb, shv.as.string),
                                &snap, i, state, order, &on, circ);
            }
        }

        long evaluated = 0, changed = 0, circular = 0, unsupported_n = 0;
        for (size_t k = 0; k < on; k++) {
            size_t i = order[k];
            XlsxSnapCell *c = &snap.cells[i];
            if (!c->formula) continue;
            if (circ[i]) { circular++; continue; }
            /* Same rule as the workbook-wide walk: refused, cache untouched. */
            if (c->array_formula) { unsupported_n++; continue; }
            int unsup = 0;
            char un[64] = "";
            XlsxVal v = xlsx_eval_formula_in(wb, &snap, shv.as.string, &pool,
                                             c->formula, c->row, c->col, &unsup, un, sizeof un);
            evaluated++;
            if (unsup) { unsupported_n++; xv_free(v); continue; }

            /* Write the result back into the SNAPSHOT before evaluating
             * anything downstream — that is the whole point of the ordering. */
            int differs = 0;
            if (v.kind != c->kind) differs = 1;
            else if (v.kind == XV_NUM && xlsx_num_differs(v.num, c->num)) differs = 1;
            else if (v.kind == XV_BOOL && ((int)v.num != 0) != ((int)c->num != 0)) differs = 1;
            else if ((v.kind == XV_STR || v.kind == XV_ERR) &&
                     strcmp(v.str ? v.str : "", c->str ? c->str : "") != 0) differs = 1;
            if (differs) {
                changed++;
                free(c->str);
                c->str = NULL;
                c->kind = v.kind;
                c->num = v.num;
                if (v.str) c->str = copy_string(v.str);
            }
            xv_free(v);
        }

        /* Persist the recalculated values into the sheet part. */
        if (changed > 0) {
            xlsx_writeback_sheet(wb, shv.as.string, &snap);
        }

        free(state); free(circ); free(order);
        xlsx_pool_free(&pool);
        xlsx_snap_free(&snap);
        value_free(wbv); value_free(shv);

        RecordField *fields = calloc(4, sizeof(RecordField));
        if (!fields) abort();
        fields[0].name = field_name_new("evaluated");
        fields[0].value = cell_alloc(); *fields[0].value = value_number_exact((long long)evaluated);
        fields[1].name = field_name_new("changed");
        fields[1].value = cell_alloc(); *fields[1].value = value_number_exact((long long)changed);
        fields[2].name = field_name_new("circular");
        fields[2].value = cell_alloc(); *fields[2].value = value_number_exact((long long)circular);
        fields[3].name = field_name_new("unsupported");
        fields[3].value = cell_alloc(); *fields[3].value = value_number_exact((long long)unsupported_n);
        return value_record(fields, 4);
    }

    char message[160];
    snprintf(message, sizeof message, "unknown xlsx function: %s", name);
    return xlsx_raise(message);
#endif
}
