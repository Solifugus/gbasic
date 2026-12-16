/* SPDX-License-Identifier: Apache-2.0 */
#ifndef GBASIC_LDAP_DYNAMIC_H
#define GBASIC_LDAP_DYNAMIC_H

/* OPENLDAP IS OPENED, NOT LINKED, ON WINDOWS -- src/pq_dynamic.h carries the
 * reasoning in full and it is the same reasoning: a link-time -lldap lands in
 * the dynamic region, and the link that would carry it is the one every
 * program `gbasic --build` makes uses, so each of them would need the DLLs
 * beside it (docs/windows_port_status.md §50.3). This is that table again, for
 * the 18 functions src/modules/ldap.c calls, each verified against OpenLDAP's
 * own ldap.h and lber.h rather than assumed.
 *
 * NINETEEN, not the eighteen a first pass found: `\b(ldap_|ber_)[A-Za-z_]+`
 * excludes DIGITS, so ldap_err2string was invisible to it. The link caught
 * it -- with LDAP_LIBS empty a missed function is an undefined symbol, which
 * is why that failure mode was the one to want.
 *
 * TWO LIBRARIES, which libpq did not need: `ber_*` live in liblber, not
 * libldap. MSYS2's libldap.dll depends on liblber.dll, so loading the first
 * brings the second into the process -- but GetProcAddress against the libldap
 * handle will NOT find a liblber symbol, so both are opened and each name is
 * looked for in libldap first and liblber second.
 */

#if HAVE_LDAP && defined(_WIN32)

#define GB_LDAP_FUNCTIONS(X) \
    X(ber_bvfree) \
    X(ber_free) \
    X(ldap_err2string) \
    X(ldap_first_attribute) \
    X(ldap_first_entry) \
    X(ldap_get_dn) \
    X(ldap_get_option) \
    X(ldap_get_values_len) \
    X(ldap_initialize) \
    X(ldap_memfree) \
    X(ldap_msgfree) \
    X(ldap_next_attribute) \
    X(ldap_next_entry) \
    X(ldap_sasl_bind_s) \
    X(ldap_search_ext_s) \
    X(ldap_set_option) \
    X(ldap_start_tls_s) \
    X(ldap_unbind_ext_s) \
    X(ldap_value_free_len)
#define GB_LDAP_MEMBER(f) __typeof__(&f) f;
static struct {
    GB_LDAP_FUNCTIONS(GB_LDAP_MEMBER)
    void *ldap;
    void *lber;
    const char *missing;
} gb_ldap;

/* Opened on the first ldap.connect, remembered on failure. The message names
 * the files for the same reason pg's does: this binary HAS ldap support and
 * the machine has not got the library. */
static const char *gb_ldap_load(void) {
    if (gb_ldap.ldap) {
        return NULL;
    }
    if (gb_ldap.missing) {
        return gb_ldap.missing;
    }
    void *dl = gb_dl_open("libldap.dll");
    void *bl = gb_dl_open("liblber.dll");
    if (!dl || !bl) {
        gb_dl_close(dl);
        gb_dl_close(bl);
        return gb_ldap.missing =
            "libldap.dll and liblber.dll could not both be loaded, so LDAP is "
            "unavailable: this gbasic was built with ldap support, but the "
            "OpenLDAP libraries are not beside it or on the PATH";
    }
    GbDlFn sym;
#define GB_LDAP_BIND(f) \
    if (!(sym = gb_dl_sym(dl, #f)) && !(sym = gb_dl_sym(bl, #f))) { \
        gb_dl_close(dl); \
        gb_dl_close(bl); \
        return gb_ldap.missing = "OpenLDAP here is missing " #f \
            ", so it is too old for this gbasic"; \
    } \
    gb_ldap.f = (__typeof__(&f))sym;
    GB_LDAP_FUNCTIONS(GB_LDAP_BIND)
#undef GB_LDAP_BIND
    gb_ldap.ldap = dl;
    gb_ldap.lber = bl;
    return NULL;
}

/* Every call site, redirected. Written out because a macro cannot emit a
 * #define; the list above is the one that must stay in step. */
#define ber_bvfree gb_ldap.ber_bvfree
#define ber_free gb_ldap.ber_free
#define ldap_err2string gb_ldap.ldap_err2string
#define ldap_first_attribute gb_ldap.ldap_first_attribute
#define ldap_first_entry gb_ldap.ldap_first_entry
#define ldap_get_dn gb_ldap.ldap_get_dn
#define ldap_get_option gb_ldap.ldap_get_option
#define ldap_get_values_len gb_ldap.ldap_get_values_len
#define ldap_initialize gb_ldap.ldap_initialize
#define ldap_memfree gb_ldap.ldap_memfree
#define ldap_msgfree gb_ldap.ldap_msgfree
#define ldap_next_attribute gb_ldap.ldap_next_attribute
#define ldap_next_entry gb_ldap.ldap_next_entry
#define ldap_sasl_bind_s gb_ldap.ldap_sasl_bind_s
#define ldap_search_ext_s gb_ldap.ldap_search_ext_s
#define ldap_set_option gb_ldap.ldap_set_option
#define ldap_start_tls_s gb_ldap.ldap_start_tls_s
#define ldap_unbind_ext_s gb_ldap.ldap_unbind_ext_s
#define ldap_value_free_len gb_ldap.ldap_value_free_len
#endif   /* HAVE_LDAP && _WIN32 */

#endif   /* GBASIC_LDAP_DYNAMIC_H */
