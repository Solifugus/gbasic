' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.

' soap: a SOAP client for services outside the program (docs/soap_design.md),
' increment 1: an envelope of SOAP 1.1 or 1.2 posted to an endpoint, its
' answer the Body's first element, a Fault raised with its parts in
' error.details. No server: a gBASIC program serves REST.
'
'   c = soap.client("https://vendor.example/quote", { version: "1.1" })
'   body = soap.element("GetQuote", { symbol: "ACME" }, { ns: "urn:quotes" })
'   r = soap.call(c, "urn:quotes#GetQuote", body)
'   v = soap.values(r)            ' { price: "12.5", ... }, text as sent
'
' What a service's WSDL says (its operations, the types of their parts) is
' increment 2; until then values come back as the text the service sent.

library soap
    load xml
    load webclient

    function _ns_of(version)
        if version = "1.2" then
            return "http://www.w3.org/2003/05/soap-envelope"
        end if
        return "http://schemas.xmlsoap.org/soap/envelope/"
    end function

    ' A client: where, which SOAP, and what every call carries. Options:
    ' version ("1.1", the default, or "1.2"), headers (HTTP headers, such as
    ' Authorization), header (SOAP Header blocks, as XML text), timeout
    ' (seconds, 60 by default). Any other option is refused by name.
    function client(endpoint, options)
        if not is_string(endpoint) or endpoint = "" then
            error "soap.client expects the service's address as text, such as \"https://vendor.example/service\""
        end if
        c = { endpoint: endpoint, version: "1.1", headers: {}, header: [], timeout: 60, security: {} }
        if is_unknown(options) or is_nothing(options) then
            return c
        end if
        if not is_record(options) then
            error "soap.client's options are a record, such as { version: \"1.2\" }, not " + type(options)
        end if
        for each k in keys(options)
            v = options[k]
            if k = "version" then
                if v != "1.1" and v != "1.2" then
                    error "soap.client: version is \"1.1\" or \"1.2\", not " + string(v)
                end if
                c.version = v
            else if k = "headers" then
                if not is_record(v) then
                    error "soap.client: headers is a record of HTTP headers, such as { Authorization: \"Basic ...\" }"
                end if
                c.headers = v
            else if k = "header" then
                c.header = _header_blocks(v, "soap.client")
            else if k = "timeout" then
                if not is_number(v) or v <= 0 then
                    error "soap.client: timeout is a number of seconds, more than 0"
                end if
                c.timeout = v
            else if k = "security" then
                c.security = _security(v)
            else
                error "soap.client: unknown option '" + k + "' (the options are: version, headers, header, timeout, security)"
            end if
        next
        return c
    end function

    function _header_blocks(v, who)
        if is_string(v) then
            return [v]
        end if
        if not is_array(v) then
            error who + ": header is a SOAP Header block as XML text, or an array of them"
        end if
        for each b in v
            if not is_string(b) then
                error who + ": each SOAP Header block is XML text, such as one soap.element made"
            end if
        next
        return v
    end function

    ' Text made safe inside an element or an attribute's quotes. A NUL is no
    ' XML character at all, so it is refused rather than dropped.
    function escape(t)
        s = string(t)
        if contains(s, chr(0)) then
            error "soap: a value holds a NUL byte, which XML cannot carry"
        end if
        s = replace(s, "&", "&amp;")
        s = replace(s, "<", "&lt;")
        s = replace(s, ">", "&gt;")
        s = replace(s, "\"", "&quot;")
        return replace(s, "'", "&apos;")
    end function

    ' An element as XML text: `content` is a value (its text, escaped), an
    ' absence (an empty element marked xsi:nil), an array of XML texts (child
    ' elements made already), or a record (a child element for each field, in
    ' order, made the same way; an array field repeats its element). Options:
    ' ns (the namespace; the element and its children are in it, as
    ' elementFormDefault="qualified" has them), prefix ("m" by default),
    ' qualify (false: the children are in no namespace, as "unqualified"),
    ' attrs (a record of attributes).
    function element(name, content, options)
        ns = ""
        prefix = "m"
        qualify = true
        attrs = {}
        if is_record(options) then
            for each k in keys(options)
                if k = "ns" then
                    ns = options.ns
                else if k = "prefix" then
                    prefix = options.prefix
                else if k = "qualify" then
                    qualify = options.qualify
                else if k = "attrs" then
                    attrs = options.attrs
                else
                    error "soap.element: unknown option '" + k + "' (the options are: ns, prefix, qualify, attrs)"
                end if
            next
        else if not (is_unknown(options) or is_nothing(options)) then
            error "soap.element's options are a record, such as { ns: \"urn:quotes\" }"
        end if
        if not _is_name(name) then
            error "soap.element: '" + string(name) + "' is not an XML element name"
        end if
        return _element(name, content, ns, prefix, qualify, attrs, true)
    end function

    function _is_name(n)
        if not is_string(n) or n = "" then
            return false
        end if
        ' match answers unknown when nothing matches
        return not is_unknown(match(n, regex("^[A-Za-z_][A-Za-z0-9_.-]*$")))
    end function

    function _element(name, content, ns, prefix, qualify, attrs, top)
        tag = name
        open_attrs = ""
        if ns != "" and (top or qualify) then
            tag = prefix + ":" + name
            if top then
                open_attrs = " xmlns:" + prefix + "=\"" + escape(ns) + "\""
            end if
        end if
        for each a in keys(attrs)
            open_attrs = open_attrs + " " + a + "=\"" + escape(attrs[a]) + "\""
        next
        if is_unknown(content) or is_nothing(content) then
            return "<" + tag + open_attrs + " xsi:nil=\"true\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"/>"
        end if
        inner = ""
        if is_array(content) then
            for each child in content
                if not is_string(child) then
                    error "soap.element: an array's elements are XML texts, such as soap.element makes; this is " + type(child)
                end if
                inner = inner + child
            next
        else if is_record(content) then
            for each k in keys(content)
                if not _is_name(k) then
                    error "soap.element: the field '" + k + "' is not an XML element name"
                end if
                v = content[k]
                if is_array(v) then
                    for each one in v
                        inner = inner + _element(k, one, ns, prefix, qualify, {}, false)
                    next
                else
                    inner = inner + _element(k, v, ns, prefix, qualify, {}, false)
                end if
            next
        else if type(content) = "boolean" then
            if content then
                inner = "true"
            else
                inner = "false"
            end if
        else
            inner = escape(content)
        end if
        return "<" + tag + open_attrs + ">" + inner + "</" + tag + ">"
    end function

    ' The envelope a call sends: the client's Header blocks and the call's,
    ' then the body, which is XML text (one element or several).
    function envelope(c, body, header)
        blocks = c.header
        for each h in header
            append(blocks, h)
        next
        if count(keys(default(c["security"], {}))) > 0 then
            return _secured_envelope(c, body, blocks)
        end if
        e = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        e = e + "<soap:Envelope xmlns:soap=\"" + _ns_of(c.version) + "\">"
        if count(blocks) > 0 then
            e = e + "<soap:Header>" + join(blocks, "") + "</soap:Header>"
        end if
        return e + "<soap:Body>" + body + "</soap:Body></soap:Envelope>"
    end function

    ' The HTTP headers a call sends: SOAP 1.1 names the action in SOAPAction
    ' (quoted, as the specification writes it); SOAP 1.2 in the content type.
    function http_headers(c, action)
        h = {}
        if c.version = "1.2" then
            h["Content-Type"] = "application/soap+xml; charset=utf-8; action=\"" + action + "\""
        else
            h["Content-Type"] = "text/xml; charset=utf-8"
            h["SOAPAction"] = "\"" + action + "\""
        end if
        for each k in keys(c.headers)
            h[k] = c.headers[k]
        next
        return h
    end function

    ' Call `action` with `body` (XML text). Answers the first element of the
    ' reply's Body (an xml node), or unknown for an empty Body. A Fault is
    ' raised: its code and reason in the message, and error.details { fault,
    ' subfault, reason, actor, detail, status, version } (fault and subfault
    ' its codes, as "soap:Client"; detail its Detail's content as XML text;
    ' actor 1.1's faultactor or 1.2's Node). Options: header (Header
    ' blocks for this call only). Anything else that is not a SOAP envelope
    ' of the client's version is raised saying what came back.
    function call(c, action, body, options)
        if not is_record(c) or not has(c, "endpoint") then
            error "soap.call expects a client from soap.client first"
        end if
        if not is_string(action) then
            error "soap.call: the action is text (a SOAPAction, such as \"urn:quotes#GetQuote\"); \"\" for none"
        end if
        if not is_string(body) then
            error "soap.call: the body is XML text, such as soap.element makes, not " + type(body)
        end if
        if contains(action, "\"") or contains(action, "\n") or contains(action, "\r") then
            error "soap.call: the action cannot hold a quote or a line break"
        end if
        header = []
        if is_record(options) then
            for each k in keys(options)
                if k = "header" then
                    header = _header_blocks(options.header, "soap.call")
                else
                    error "soap.call: unknown option '" + k + "' (the option is: header)"
                end if
            next
        end if
        req = { method: "POST", url: c.endpoint, headers: http_headers(c, action),
                body: envelope(c, body, header), timeout: c.timeout }
        resp = webclient.request(req)
        return reply(c, resp.status, resp.body)
    end function

    ' What an HTTP answer means, for a client of that version: the Body's
    ' first element, or a raise. Public so a transport other than webclient
    ' (a test's, or a queue's) can be read the same way.
    function reply(c, status, text)
        return _reply_body(c, status, text).first
    end function

    function _reply_body(c, status, text)
        doc = _parse(text)
        if is_unknown(doc) then
            if status != 200 then
                error "soap.call: HTTP " + string(status) + " from " + c.endpoint + ", and not a SOAP envelope: " + _brief(text)
            end if
            error "soap.call: the answer from " + c.endpoint + " is not XML: " + _brief(text)
        end if
        if doc.name != "Envelope" then
            error "soap.call: HTTP " + string(status) + " from " + c.endpoint + ", and not a SOAP envelope: " + _brief(text)
        end if
        if doc.ns != _ns_of(c.version) then
            other = "1.1"
            if doc.ns = _ns_of("1.1") then
                other = "1.1"
            else if doc.ns = _ns_of("1.2") then
                other = "1.2"
            else
                other = "an unknown"
            end if
            error "soap.call: " + c.endpoint + " answered a SOAP " + other + " envelope to a SOAP " + c.version + " request; give the client { version: \"" + other + "\" }"
        end if
        b = _child(doc, "Body", doc.ns)
        if is_unknown(b) then
            error "soap.call: the envelope from " + c.endpoint + " has no Body"
        end if
        first = unknown
        for each k in b.children
            if is_record(k) and is_unknown(first) then
                first = k
            end if
        next
        if not is_unknown(first) and first.name = "Fault" and first.ns = doc.ns then
            _raise_fault(c, status, first)
        end if
        if status != 200 then
            error "soap.call: HTTP " + string(status) + " from " + c.endpoint + " with a SOAP answer that is not a Fault"
        end if
        if has(default(c["security"], {}), "verify") then
            _verify_answer(c, text, doc, b)
        end if
        ' the Body, with the envelope's prefixes in scope, for a WSDL's reading
        return { first: first, body: b, scope: _scope(_scope({}, doc), b) }
    end function

    function _parse(text)
        on error goto next
        ' white space kept: a value's spaces are the value's (xml.text trims)
        d = xml.parse(text, { keep_space: true })
        if error then
            return unknown
        end if
        return d
    end function

    function _brief(text)
        t = trim(replace(replace(string(text), "\r", " "), "\n", " "))
        if len(t) > 120 then
            return left(t, 117) + "..."
        end if
        if t = "" then
            return "(an empty body)"
        end if
        return t
    end function

    ' the first child element named `name` in namespace `ns` ("" for none)
    function _child(node, name, ns)
        if not is_record(node) then
            return unknown
        end if
        for each k in node.children
            if is_record(k) and k.name = name then
                kns = k.ns
                if is_nothing(kns) or is_unknown(kns) then
                    kns = ""
                end if
                if kns = ns then
                    return k
                end if
            end if
        next
        return unknown
    end function

    function _text_or_empty(node)
        if is_unknown(node) then
            return ""
        end if
        return trim(_text_of(node))
    end function

    ' an element's text exactly as sent, its text children joined
    function _text_of(node)
        out = ""
        for each k in node.children
            if is_string(k) then
                out = out + k
            end if
        next
        return out
    end function

    ' a node's element children as XML text, as the service wrote them
    function _inner_xml(node)
        if is_unknown(node) then
            return ""
        end if
        out = ""
        for each k in node.children
            if is_record(k) then
                out = out + xml.encode(k)
            else
                out = out + escape(k)
            end if
        next
        return out
    end function

    function _raise_fault(c, status, f)
        d = { code: "", subcode: "", reason: "", actor: "", detail: "", status: status, version: c.version }
        if c.version = "1.2" then
            ns = f.ns
            code = _child(f, "Code", ns)
            d.code = _text_or_empty(_child(code, "Value", ns))
            d.subcode = _text_or_empty(_child(_child(code, "Subcode", ns), "Value", ns))
            d.reason = _text_or_empty(_child(_child(f, "Reason", ns), "Text", ns))
            d.actor = _text_or_empty(_child(f, "Node", ns))
            d.detail = _inner_xml(_child(f, "Detail", ns))
        else
            ' SOAP 1.1's fault parts are in no namespace
            d.code = _text_or_empty(_child(f, "faultcode", ""))
            d.reason = _text_or_empty(_child(f, "faultstring", ""))
            d.actor = _text_or_empty(_child(f, "faultactor", ""))
            d.detail = _inner_xml(_child(f, "detail", ""))
        end if
        error { message: "soap.call: " + c.endpoint + " answered a fault: " + d.code + ": " + d.reason, source: "soap",
                fault: d.code, subfault: d.subcode, reason: d.reason, actor: d.actor, detail: d.detail,
                status: d.status, version: d.version }
    end function

    ' An element's content as values: a child holding only text is that text
    ' (xsi:nil, unknown), one holding elements a record of them, a name
    ' repeated an array; attributes are left out (read them from the node).
    ' Text stays text: what type a part is, is the WSDL's (increment 2).
    function values(node)
        if is_unknown(node) then
            return unknown
        end if
        if not is_record(node) or not has(node, "children") then
            error "soap.values expects an element, such as soap.call answers"
        end if
        if _is_nil(node) then
            return unknown
        end if
        has_elements = false
        for each k in node.children
            if is_record(k) then
                has_elements = true
            end if
        next
        if not has_elements then
            return _text_of(node)
        end if
        out = {}
        seen = {}
        for each k in node.children
            if is_record(k) then
                v = values(k)
                if has(out, k.name) then
                    if not has(seen, k.name) then
                        out[k.name] = [out[k.name]]
                        seen[k.name] = true
                    end if
                    out[k.name] = append(out[k.name], v)
                else
                    out[k.name] = v
                end if
            end if
        next
        return out
    end function

    function _is_nil(node)
        for each a in keys(node.attrs)
            if (a = "nil" or ends_with(a, ":nil")) and (node.attrs[a] = "true" or node.attrs[a] = "1") then
                return true
            end if
        next
        return false
    end function

    ' ---- INCREMENT 2: A SERVICE FROM ITS WSDL (docs/soap_design.md §2) ----

    function _xs()
        return "http://www.w3.org/2001/XMLSchema"
    end function

    function _wsdl_ns()
        return "http://schemas.xmlsoap.org/wsdl/"
    end function

    ' A service read from its WSDL 1.1 (a URL, a {file}, or the text): its
    ' operations, their parts and the XML Schema types of each, so a call is
    ' made from a record and answers values of the schema's types. Options:
    ' port (a port's name), version ("1.1"/"1.2": which binding), endpoint
    ' (instead of the port's address), base (where text given directly
    ' sits, for its relative imports), and soap.client's headers, header,
    ' timeout.
    function service(wsdl, options)
        o = { port: "", version: "", endpoint: "", base: "", client: {} }
        if is_record(options) then
            for each k in keys(options)
                v = options[k]
                if k = "port" or k = "version" or k = "endpoint" or k = "base" then
                    if not is_string(v) then
                        error "soap.service: " + k + " is text"
                    end if
                    o[k] = v
                else if k = "headers" or k = "header" or k = "timeout" or k = "security" then
                    o.client[k] = v
                else
                    error "soap.service: unknown option '" + k + "' (the options are: port, version, endpoint, base, headers, header, timeout, security)"
                end if
            next
        else if not (is_unknown(options) or is_nothing(options)) then
            error "soap.service's options are a record, such as { port: \"QuoteSoap12\" }"
        end if
        if o.version != "" and o.version != "1.1" and o.version != "1.2" then
            error "soap.service: version is \"1.1\" or \"1.2\", not " + o.version
        end if
        st = { docs: {}, wsdls: [], schemas: [], count: 0 }
        if type(wsdl) = "file" then
            st = _load(st, string(wsdl), "file", "")
        else if not is_string(wsdl) then
            error "soap.service expects the WSDL's URL, a {file}, or its text, not " + type(wsdl)
        else if starts_with(wsdl, "http://") or starts_with(wsdl, "https://") then
            st = _load(st, wsdl, "url", "")
        else if starts_with(trim(wsdl), "<") then
            st = _load_text(st, wsdl, o.base)
        else
            error "soap.service: '" + _brief(wsdl) + "' is not a URL (http:// or https://), a {file}, or WSDL text"
        end if
        if count(st.wsdls) = 0 then
            error "soap.service: no WSDL definitions were read (a schema alone has no operations)"
        end if
        t = _index(st)
        w = _wsdl_tables(st)
        port = _choose_port(w, o)
        ops = _operations(w, port)
        compiled = _compile_all(t, ops)
        endpoint = port.address
        if o.endpoint != "" then
            endpoint = o.endpoint
        end if
        copts = o.client
        copts.version = port.version
        c = client(endpoint, copts)
        return { endpoint: endpoint, version: port.version, port: port.name, client: c,
                 operations: ops, types: compiled, call: _svc_call }
    end function

    ' -- loading: each document once, its imports and includes followed --

    function _load(st, location, how, chameleon)
        if has(st.docs, location) then
            return st
        end if
        st.count = st.count + 1
        if st.count > 50 then
            error "soap.service: more than 50 documents are imported; " + location + " is the 51st"
        end if
        st.docs[location] = true
        text = ""
        if how = "url" then
            resp = webclient.request({ method: "GET", url: location, timeout: 60 })
            if resp.status != 200 then
                error "soap.service: HTTP " + string(resp.status) + " fetching " + location
            end if
            text = resp.body
        else
            if not exists(location) then
                error "soap.service: there is no file " + location
            end if
            text = read({file}location)
        end if
        return _read_doc(st, text, location, how, chameleon)
    end function

    function _load_text(st, text, base)
        how = "text"
        if starts_with(base, "http://") or starts_with(base, "https://") then
            how = "url"
        else if base != "" then
            how = "file"
        end if
        st.docs["#text"] = true
        return _read_doc(st, text, base, how, "")
    end function

    function _read_doc(st, text, where, how, chameleon)
        doc = _parse(text)
        if is_unknown(doc) then
            error "soap.service: " + _where(where) + " is not XML: " + _brief(text)
        end if
        scope = _scope({}, doc)
        if doc.name = "definitions" and doc.ns = _wsdl_ns() then
            append(st.wsdls, { node: doc, scope: scope, where: where })
            for each k in doc.children
                if is_record(k) and k.ns = _wsdl_ns() and k.name = "import" then
                    loc = default(k.attrs["location"], "")
                    if loc = "" then
                        error "soap.service: a wsdl:import in " + _where(where) + " names no location"
                    end if
                    r = _resolve(where, how, loc)
                    st = _load(st, r.location, r.how, "")
                else if is_record(k) and k.ns = _wsdl_ns() and k.name = "types" then
                    tscope = _scope(scope, k)
                    for each sc in k.children
                        if is_record(sc) and sc.ns = _xs() and sc.name = "schema" then
                            st = _schema(st, sc, tscope, where, how, "")
                        end if
                    next
                end if
            next
            return st
        end if
        if doc.name = "schema" and doc.ns = _xs() then
            return _schema(st, doc, {}, where, how, chameleon)
        end if
        if doc.ns = "http://www.w3.org/ns/wsdl" then
            error "soap.service: " + _where(where) + " is WSDL 2.0, which is not read (WSDL 1.1 is what services publish)"
        end if
        error "soap.service: " + _where(where) + " is neither a WSDL nor an XML Schema: its root is <" + doc.qname + ">"
    end function

    function _where(where)
        if where = "" then
            return "the WSDL text"
        end if
        return where
    end function

    function _schema(st, node, outer, where, how, chameleon)
        scope = _scope(outer, node)
        tns = default(node.attrs["targetNamespace"], chameleon)
        append(st.schemas, { node: node, scope: scope, tns: tns, where: where,
                             efd: default(node.attrs["elementFormDefault"], "unqualified") = "qualified",
                             afd: default(node.attrs["attributeFormDefault"], "unqualified") = "qualified" })
        for each k in node.children
            if is_record(k) and k.ns = _xs() then
                if k.name = "import" or k.name = "include" then
                    loc = default(k.attrs["schemaLocation"], "")
                    if loc != "" then
                        r = _resolve(where, how, loc)
                        cham = ""
                        if k.name = "include" then
                            cham = tns
                        end if
                        st = _load(st, r.location, r.how, cham)
                    end if
                else if k.name = "redefine" then
                    error "soap.service: xs:redefine in " + _where(where) + " is not read"
                end if
            end if
        next
        return st
    end function

    ' where `loc` is, named from a document at `where`
    function _resolve(where, how, loc)
        if starts_with(loc, "http://") or starts_with(loc, "https://") then
            return { location: loc, how: "url" }
        end if
        if how = "text" then
            error "soap.service: the WSDL text imports '" + loc + "', which is relative to nothing; give the option base (the WSDL's own URL or file)"
        end if
        if how = "url" then
            b = where
            q = find(b, "?")
            if not is_nothing(q) then
                b = left(b, q)
            end if
            if starts_with(loc, "/") then
                at = find(mid(b, 8), "/")
                if is_nothing(at) then
                    return { location: b + loc, how: "url" }
                end if
                return { location: left(b, 8 + at) + loc, how: "url" }
            end if
            cut = b
            while not ends_with(cut, "/") and len(cut) > 0
                cut = left(cut, len(cut) - 1)
            end while
            return { location: _url_tidy(cut + loc), how: "url" }
        end if
        if is_absolute_path(loc) then
            return { location: normal_path(loc), how: "file" }
        end if
        return { location: normal_path(join_path(directory_name(where), loc)), how: "file" }
    end function

    ' "a/b/../c" in a URL's path, as a browser resolves it
    function _url_tidy(u)
        at = find(mid(u, 8), "/")
        if is_nothing(at) then
            return u
        end if
        head = left(u, 8 + at)
        out = []
        for each part in split(mid(u, 8 + at + 1), "/")
            if part = ".." then
                if count(out) > 0 then
                    take_last(out)
                end if
            else if part != "." then
                append(out, part)
            end if
        next
        return head + "/" + join(out, "/")
    end function

    ' the prefixes in scope under `node`: those above, and its own xmlns
    function _scope(outer, node)
        sc = outer
        for each a in keys(node.attrs)
            if a = "xmlns" then
                sc["#default"] = node.attrs[a]
            else if starts_with(a, "xmlns:") then
                sc[mid(a, 6)] = node.attrs[a]
            end if
        next
        return sc
    end function

    ' a QName written in an attribute ("tns:Quote") as "{namespace}Quote"
    function _qname(scope, text, where)
        at = find(text, ":")
        if is_nothing(at) then
            return "{" + default(scope["#default"], "") + "}" + text
        end if
        p = left(text, at)
        if not has(scope, p) then
            error "soap.service: the prefix '" + p + "' in '" + text + "' (" + _where(where) + ") is not declared"
        end if
        return "{" + scope[p] + "}" + mid(text, at + 1)
    end function

    function _local(key)
        at = find(key, "}")
        if is_nothing(at) then
            return key
        end if
        return mid(key, at + 1)
    end function

    function _ns_of_key(key)
        at = find(key, "}")
        if is_nothing(at) then
            return ""
        end if
        return mid(key, 1, at - 1)
    end function

    ' -- the schemas' global declarations, by {namespace}name --

    function _index(st)
        t = { types: {}, elements: {}, groups: {}, attribute_groups: {}, attributes: {} }
        for each sc in st.schemas
            ctx = { scope: sc.scope, tns: sc.tns, efd: sc.efd, afd: sc.afd, where: sc.where }
            for each k in sc.node.children
                if is_record(k) and k.ns = _xs() and has(k.attrs, "name") then
                    key = "{" + sc.tns + "}" + k.attrs["name"]
                    entry = { node: k, ctx: ctx }
                    entry.ctx.scope = _scope(sc.scope, k)
                    if k.name = "complexType" or k.name = "simpleType" then
                        t.types[key] = entry
                    else if k.name = "element" then
                        t.elements[key] = entry
                    else if k.name = "group" then
                        t.groups[key] = entry
                    else if k.name = "attributeGroup" then
                        t.attribute_groups[key] = entry
                    else if k.name = "attribute" then
                        t.attributes[key] = entry
                    end if
                end if
            next
        next
        return t
    end function

    ' -- the WSDL's messages, port types, bindings and ports --

    function _wsdl_tables(st)
        w = { messages: {}, port_types: {}, bindings: {}, ports: [] }
        for each d in st.wsdls
            tns = default(d.node.attrs["targetNamespace"], "")
            for each k in d.node.children
                if is_record(k) and k.ns = _wsdl_ns() then
                    scope = _scope(d.scope, k)
                    key = "{" + tns + "}" + default(k.attrs["name"], "")
                    if k.name = "message" then
                        parts = []
                        for each p in _kids(k, _wsdl_ns(), "part")
                            ps = _scope(scope, p)
                            part = { name: default(p.attrs["name"], ""), element: "", type: "" }
                            if has(p.attrs, "element") then
                                part.element = _qname(ps, p.attrs["element"], d.where)
                            else if has(p.attrs, "type") then
                                part.type = _qname(ps, p.attrs["type"], d.where)
                            end if
                            append(parts, part)
                        next
                        w.messages[key] = parts
                    else if k.name = "portType" then
                        ops = {}
                        for each op in _kids(k, _wsdl_ns(), "operation")
                            io = { input: "", output: "" }
                            for each which in ["input", "output"]
                                for each m in _kids(op, _wsdl_ns(), which)
                                    io[which] = _qname(_scope(scope, m), m.attrs["message"], d.where)
                                next
                            next
                            ops[op.attrs["name"]] = io
                        next
                        w.port_types[key] = ops
                    else if k.name = "binding" then
                        w.bindings[key] = _binding(k, scope, d.where)
                    else if k.name = "service" then
                        for each p in _kids(k, _wsdl_ns(), "port")
                            for each a in p.children
                                if is_record(a) and a.name = "address" and (a.ns = _soap_binding_ns("1.1") or a.ns = _soap_binding_ns("1.2")) then
                                    append(w.ports, { name: p.attrs["name"], service: default(k.attrs["name"], ""),
                                                      binding: _qname(_scope(scope, p), p.attrs["binding"], d.where),
                                                      address: default(a.attrs["location"], "") })
                                end if
                            next
                        next
                    end if
                end if
            next
        next
        return w
    end function

    function _soap_binding_ns(version)
        if version = "1.2" then
            return "http://schemas.xmlsoap.org/wsdl/soap12/"
        end if
        return "http://schemas.xmlsoap.org/wsdl/soap/"
    end function

    function _kids(node, ns, name)
        out = []
        for each k in node.children
            if is_record(k) and k.ns = ns and k.name = name then
                append(out, k)
            end if
        next
        return out
    end function

    ' a binding: its port type, its SOAP version, and each operation's
    ' action, style and use (unknown where it is not a SOAP binding)
    function _binding(k, scope, where)
        b = { type: _qname(scope, k.attrs["type"], where), version: "", style: "document", ops: {} }
        for each c in k.children
            if is_record(c) and c.name = "binding" and (c.ns = _soap_binding_ns("1.1") or c.ns = _soap_binding_ns("1.2")) then
                b.version = "1.1" if c.ns = _soap_binding_ns("1.1") else "1.2"
                b.style = default(c.attrs["style"], "document")
            end if
        next
        for each op in _kids(k, _wsdl_ns(), "operation")
            o = { action: "", style: b.style, use: "literal", headers: [] }
            for each c in op.children
                if is_record(c) and c.name = "operation" and c.ns != _wsdl_ns() then
                    o.action = default(c.attrs["soapAction"], "")
                    o.style = default(c.attrs["style"], b.style)
                else if is_record(c) and c.ns = _wsdl_ns() and (c.name = "input" or c.name = "output") then
                    for each bb in c.children
                        if is_record(bb) and bb.name = "body" then
                            if default(bb.attrs["use"], "literal") = "encoded" then
                                o.use = "encoded"
                            end if
                        else if is_record(bb) and bb.name = "header" and c.name = "input" then
                            append(o.headers, default(bb.attrs["part"], ""))
                        end if
                    next
                end if
            next
            b.ops[op.attrs["name"]] = o
        next
        return b
    end function

    function _choose_port(w, o)
        soap_ports = []
        for each p in w.ports
            if not has(w.bindings, p.binding) then
                error "soap.service: port " + p.name + " names the binding " + p.binding + ", which is not defined"
            end if
            b = w.bindings[p.binding]
            if b.version != "" then
                p.version = b.version
                append(soap_ports, p)
            end if
        next
        if count(soap_ports) = 0 then
            error "soap.service: the WSDL has no SOAP port (a port whose binding is soap or soap12)"
        end if
        kept = []
        for each p in soap_ports
            if (o.port = "" or p.name = o.port) and (o.version = "" or p.version = o.version) then
                append(kept, p)
            end if
        next
        if count(kept) = 1 then
            return kept[0]
        end if
        names = []
        for each p in soap_ports
            append(names, p.name + " (SOAP " + p.version + ")")
        next
        if count(kept) = 0 then
            error "soap.service: no port matches; the SOAP ports are " + join(names, ", ")
        end if
        error "soap.service: the WSDL has " + string(count(kept)) + " SOAP ports, so say which with the option port or version: " + join(names, ", ")
    end function

    ' each operation of the port's binding: its action and its parts
    function _operations(w, port)
        b = w.bindings[port.binding]
        if not has(w.port_types, b.type) then
            error "soap.service: the binding names the port type " + b.type + ", which is not defined"
        end if
        pt = w.port_types[b.type]
        ops = []
        for each name in keys(b.ops)
            bo = b.ops[name]
            if bo.style = "rpc" then
                error "soap.service: operation " + name + " is rpc style, which is not read (document/literal is)"
            end if
            if bo.use = "encoded" then
                error "soap.service: operation " + name + " is SOAP-encoded (use=\"encoded\"), which is not read (literal is)"
            end if
            if not has(pt, name) then
                error "soap.service: the binding's operation " + name + " is not in its port type"
            end if
            op = { name: name, action: bo.action, input: [], output: [], headers: [] }
            for each which in ["input", "output"]
                mkey = pt[name][which]
                if mkey != "" then
                    if not has(w.messages, mkey) then
                        error "soap.service: operation " + name + "'s " + which + " names the message " + mkey + ", which is not defined"
                    end if
                    for each part in w.messages[mkey]
                        if part.element = "" then
                            error "soap.service: operation " + name + "'s part " + part.name + " is given by type=, not element=, which only rpc style means"
                        end if
                        if which = "input" and contains(bo.headers, part.name) then
                            append(op.headers, { name: part.name, element: part.element })
                        else
                            append(op[which], { name: part.name, element: part.element })
                        end if
                    next
                end if
            next
            append(ops, op)
        next
        return ops
    end function


    ' -- the types the operations reach, compiled once into a table --

    function _is_builtin(key)
        return starts_with(key, "{" + _xs() + "}")
    end function

    ' every element and type reachable from the operations' parts, by key:
    ' an element { kind, name, ns, type, nillable }, a complex type
    ' { kind, fields, attrs, base, value }, a simple type { kind, base, enum }.
    ' A key compiled once, so a type that contains itself is no loop.
    function _compile_all(t, ops)
        out = { elements: {}, types: {} }
        todo = []
        for each op in ops
            for each which in ["input", "output", "headers"]
                for each part in op[which]
                    append(todo, { key: part.element, what: "element" })
                next
            next
        next
        while count(todo) > 0
            item = take_last(todo)
            table = "elements" if item.what = "element" else "types"
            if not has(out[table], item.key) and not _is_builtin(item.key) then
                r = _compile_item(t, item)
                out[table][item.key] = r.entry
                for each n in r.todo
                    append(todo, n)
                next
            end if
        end while
        return out
    end function

    function _compile_item(t, item)
        if has(item, "node") then
            node = item.node
            ctx = item.ctx
        else
            table = t.elements if item.what = "element" else t.types
            if not has(table, item.key) then
                error "soap.service: the " + item.what + " " + item.key + " is not defined in the WSDL or the schemas it imports"
            end if
            node = table[item.key].node
            ctx = table[item.key].ctx
        end if
        if node.name = "element" then
            r = _element_type(node, ctx, item.key)
            r.entry = { kind: "element", name: _local(item.key), ns: _ns_of_key(item.key), type: r.type,
                        nillable: default(node.attrs["nillable"], "false") = "true" }
            return r
        end if
        if node.name = "complexType" then
            return _complex(t, node, ctx, item.key)
        end if
        if node.name = "simpleType" then
            return _simple(node, ctx, item.key)
        end if
        error "soap.service: " + item.key + " is an xs:" + node.name + ", not a type (" + _where(ctx.where) + ")"
    end function

    ' an element's type: named, written inside it, or anyType
    function _element_type(node, ctx, owner)
        if has(node.attrs, "type") then
            k = _qname(ctx.scope, node.attrs["type"], ctx.where)
            return { type: k, todo: [{ key: k, what: "type" }] }
        end if
        for each c in node.children
            if is_record(c) and c.ns = _xs() and (c.name = "complexType" or c.name = "simpleType") then
                k = owner + "#type"
                return { type: k, todo: [{ key: k, what: "type", node: c, ctx: _sub(ctx, c) }] }
            end if
        next
        return { type: "{" + _xs() + "}anyType", todo: [] }
    end function

    function _sub(ctx, node)
        c = ctx
        c.scope = _scope(ctx.scope, node)
        return c
    end function

    function _complex(t, node, ctx, key)
        r = { entry: { kind: "complex", fields: [], attrs: [], base: "", value: "" }, todo: [], choice: 0 }
        for each c in node.children
            if is_record(c) and c.ns = _xs() then
                cc = _sub(ctx, c)
                if c.name = "sequence" or c.name = "all" or c.name = "choice" or c.name = "group" then
                    r = _particle(t, c, cc, key, r, false, false, 0)
                else if c.name = "attribute" or c.name = "attributeGroup" then
                    r = _attribute(t, c, cc, key, r)
                else if c.name = "complexContent" or c.name = "simpleContent" then
                    for each d in c.children
                        if is_record(d) and d.ns = _xs() and (d.name = "extension" or d.name = "restriction") then
                            dc = _sub(cc, d)
                            base = _qname(dc.scope, d.attrs["base"], ctx.where)
                            if c.name = "simpleContent" then
                                r.entry.value = base
                                append(r.todo, { key: base, what: "type" })
                            else if d.name = "extension" then
                                r.entry.base = base
                                append(r.todo, { key: base, what: "type" })
                            end if
                            for each e in d.children
                                if is_record(e) and e.ns = _xs() then
                                    ec = _sub(dc, e)
                                    if e.name = "sequence" or e.name = "all" or e.name = "choice" or e.name = "group" then
                                        r = _particle(t, e, ec, key, r, false, false, 0)
                                    else if e.name = "attribute" or e.name = "attributeGroup" then
                                        r = _attribute(t, e, ec, key, r)
                                    else if e.name != "annotation" and e.name != "anyAttribute" and not (c.name = "simpleContent" and _is_facet(e.name)) then
                                        error "soap.service: xs:" + e.name + " in the type " + key + " is not read (" + _where(ctx.where) + ")"
                                    end if
                                end if
                            next
                        end if
                    next
                else if c.name != "annotation" and c.name != "anyAttribute" then
                    error "soap.service: xs:" + c.name + " in the type " + key + " is not read (" + _where(ctx.where) + ")"
                end if
            end if
        next
        return r
    end function

    function _is_facet(n)
        return contains(["enumeration", "pattern", "length", "minLength", "maxLength", "minInclusive", "maxInclusive",
                         "minExclusive", "maxExclusive", "totalDigits", "fractionDigits", "whiteSpace"], n)
    end function

    function _occurs(node)
        mn = number(default(node.attrs["minOccurs"], "1"))
        mx = default(node.attrs["maxOccurs"], "1")
        if mx = "unbounded" then
            return { min: mn, max: -1 }
        end if
        return { min: mn, max: number(mx) }
    end function

    ' a particle's elements into r.entry.fields: `optional` when a group
    ' around it may be absent (or is a choice's), `repeated` when one may
    ' repeat, `choice` the choice's number
    function _particle(t, c, ctx, owner, r, optional, repeated, choice)
        oc = _occurs(c)
        opt = optional or oc.min = 0
        rep = repeated or oc.max != 1
        if c.name = "element" then
            f = { name: "", ns: "", type: "", element: "", min: oc.min, max: oc.max, nillable: false, choice: choice }
            if has(c.attrs, "ref") then
                g = _qname(ctx.scope, c.attrs["ref"], ctx.where)
                f.name = _local(g)
                f.ns = _ns_of_key(g)
                f.element = g
                append(r.todo, { key: g, what: "element" })
            else
                f.name = default(c.attrs["name"], "")
                form = default(c.attrs["form"], "qualified" if ctx.efd else "unqualified")
                f.ns = ctx.tns if form = "qualified" else ""
                et = _element_type(c, ctx, owner + "/" + f.name)
                f.type = et.type
                for each n in et.todo
                    append(r.todo, n)
                next
                f.nillable = default(c.attrs["nillable"], "false") = "true"
            end if
            if optional then
                f.min = 0
            end if
            if repeated then
                f.max = -1
            end if
            append(r.entry.fields, f)
            return r
        end if
        if c.name = "any" then
            append(r.entry.fields, { name: "#any", ns: default(c.attrs["namespace"], "##any"), type: "{" + _xs() + "}anyType",
                                     element: "", min: 0 if optional else oc.min, max: -1 if repeated else oc.max,
                                     nillable: false, choice: choice })
            return r
        end if
        if c.name = "group" then
            g = _qname(ctx.scope, c.attrs["ref"], ctx.where)
            if not has(t.groups, g) then
                error "soap.service: the group " + g + " is not defined (" + _where(ctx.where) + ")"
            end if
            gd = t.groups[g]
            for each m in gd.node.children
                if is_record(m) and m.ns = _xs() and (m.name = "sequence" or m.name = "choice" or m.name = "all") then
                    r = _particle(t, m, _sub(gd.ctx, m), owner, r, opt, rep, choice)
                end if
            next
            return r
        end if
        if c.name = "sequence" or c.name = "all" or c.name = "choice" then
            ch = choice
            if c.name = "choice" then
                r.choice = r.choice + 1
                ch = r.choice
                opt = true
            end if
            for each m in c.children
                if is_record(m) and m.ns = _xs() and m.name != "annotation" then
                    r = _particle(t, m, _sub(ctx, m), owner, r, opt, rep, ch)
                end if
            next
            return r
        end if
        if c.name = "annotation" then
            return r
        end if
        error "soap.service: xs:" + c.name + " in the type " + owner + " is not read (" + _where(ctx.where) + ")"
    end function

    function _attribute(t, c, ctx, owner, r)
        if c.name = "attributeGroup" then
            g = _qname(ctx.scope, c.attrs["ref"], ctx.where)
            if not has(t.attribute_groups, g) then
                error "soap.service: the attributeGroup " + g + " is not defined (" + _where(ctx.where) + ")"
            end if
            gd = t.attribute_groups[g]
            for each m in gd.node.children
                if is_record(m) and m.ns = _xs() and (m.name = "attribute" or m.name = "attributeGroup") then
                    r = _attribute(t, m, _sub(gd.ctx, m), owner, r)
                end if
            next
            return r
        end if
        a = { name: "", ns: "", type: "{" + _xs() + "}string", required: default(c.attrs["use"], "optional") = "required" }
        if has(c.attrs, "ref") then
            g = _qname(ctx.scope, c.attrs["ref"], ctx.where)
            a.name = _local(g)
            a.ns = _ns_of_key(g)
            if has(t.attributes, g) and has(t.attributes[g].node.attrs, "type") then
                gd = t.attributes[g]
                a.type = _qname(gd.ctx.scope, gd.node.attrs["type"], gd.ctx.where)
                append(r.todo, { key: a.type, what: "type" })
            end if
        else
            a.name = default(c.attrs["name"], "")
            form = default(c.attrs["form"], "qualified" if ctx.afd else "unqualified")
            a.ns = ctx.tns if form = "qualified" else ""
            if has(c.attrs, "type") then
                a.type = _qname(ctx.scope, c.attrs["type"], ctx.where)
                append(r.todo, { key: a.type, what: "type" })
            else
                for each s in c.children
                    if is_record(s) and s.ns = _xs() and s.name = "simpleType" then
                        a.type = owner + "/@" + a.name + "#type"
                        append(r.todo, { key: a.type, what: "type", node: s, ctx: _sub(ctx, s) })
                    end if
                next
            end if
        end if
        append(r.entry.attrs, a)
        return r
    end function

    function _simple(node, ctx, key)
        r = { entry: { kind: "simple", base: "{" + _xs() + "}string", enum: [], list: "" }, todo: [] }
        for each c in node.children
            if is_record(c) and c.ns = _xs() then
                if c.name = "restriction" then
                    cc = _sub(ctx, c)
                    if has(c.attrs, "base") then
                        r.entry.base = _qname(cc.scope, c.attrs["base"], ctx.where)
                        append(r.todo, { key: r.entry.base, what: "type" })
                    else
                        for each s in c.children
                            if is_record(s) and s.ns = _xs() and s.name = "simpleType" then
                                r.entry.base = key + "#base"
                                append(r.todo, { key: r.entry.base, what: "type", node: s, ctx: _sub(cc, s) })
                            end if
                        next
                    end if
                    for each e in _kids(c, _xs(), "enumeration")
                        append(r.entry.enum, default(e.attrs["value"], ""))
                    next
                else if c.name = "list" then
                    ' a list's value is its items' texts, white space between
                    cc = _sub(ctx, c)
                    if has(c.attrs, "itemType") then
                        r.entry.list = _qname(cc.scope, c.attrs["itemType"], ctx.where)
                        append(r.todo, { key: r.entry.list, what: "type" })
                    else
                        for each s in c.children
                            if is_record(s) and s.ns = _xs() and s.name = "simpleType" then
                                r.entry.list = key + "#item"
                                append(r.todo, { key: r.entry.list, what: "type", node: s, ctx: _sub(cc, s) })
                            end if
                        next
                    end if
                else if c.name != "union" and c.name != "annotation" then
                    error "soap.service: xs:" + c.name + " in the simple type " + key + " is not read (" + _where(ctx.where) + ")"
                end if
            end if
        next
        return r
    end function

    ' -- what a service holds, as text --

    ' each operation, its action, and its input and output: every element
    ' with its namespace, type, occurrences and nillable, nesting indented
    function describe(svc)
        if not is_record(svc) or not has(svc, "operations") then
            error "soap.describe expects a service from soap.service"
        end if
        lines = []
        for each op in svc.operations
            append(lines, "operation " + op.name + " action=\"" + op.action + "\"")
            for each which in ["input", "output"]
                append(lines, "  " + which)
                for each part in op[which]
                    lines = _describe_element(svc.types, part.element, "    ", lines, [])
                next
            next
        next
        return join(lines, "\n")
    end function

    function _describe_element(types, key, pad, lines, path)
        e = types.elements[key]
        line = pad + "element " + key + " :" + _type_text(types, e.type)
        if e.nillable then
            line = line + " nillable"
        end if
        append(lines, line)
        return _describe_type(types, e.type, pad + "  ", lines, path)
    end function

    ' a type's name as the description writes it: a built-in's own name, a
    ' simple type's built-in base and its values, "" for a complex type
    function _type_text(types, key)
        k = key
        en = []
        for i = 1 to 20
            if _is_builtin(k) then
                out = " " + _local(k)
                if count(en) > 0 then
                    out = out + " (" + join(en, "|") + ")"
                end if
                return out
            end if
            if not has(types.types, k) then
                return " " + k + " (not defined)"
            end if
            ty = types.types[k]
            if ty.kind = "simple" and ty.list != "" then
                return " list of" + _type_text(types, ty.list)
            end if
            if ty.kind != "simple" then
                if ty.kind = "complex" and ty.value != "" then
                    k = ty.value
                else
                    return ""
                end if
            else
                if count(en) = 0 then
                    en = ty.enum
                end if
                k = ty.base
            end if
        next
        return " (a simple type deeper than 20)"
    end function

    function _describe_type(types, key, pad, lines, path)
        if _is_builtin(key) or not has(types.types, key) or types.types[key].kind != "complex" then
            return lines
        end if
        if contains(path, key) then
            append(lines, pad + "(" + key + " again, as above)")
            return lines
        end if
        append(path, key)
        for each f in _all_fields(types, key)
            occ = " [" + string(f.min) + ".." + ("unbounded" if f.max = -1 else string(f.max)) + "]"
            if f.name = "#any" then
                append(lines, pad + "any" + occ)
            else if f.element != "" then
                ge = types.elements[f.element]
                line = pad + "{" + f.ns + "}" + f.name + " :" + _type_text(types, ge.type) + occ
                if ge.nillable then
                    line = line + " nillable"
                end if
                append(lines, line)
                lines = _describe_type(types, ge.type, pad + "  ", lines, path)
            else
                line = pad + "{" + f.ns + "}" + f.name + " :" + _type_text(types, f.type) + occ
                if f.nillable then
                    line = line + " nillable"
                end if
                append(lines, line)
                lines = _describe_type(types, f.type, pad + "  ", lines, path)
            end if
        next
        for each a in _all_attrs(types, key)
            append(lines, pad + "@{" + a.ns + "}" + a.name + " :" + _type_text(types, a.type) + (" required" if a.required else ""))
        next
        return lines
    end function

    ' a complex type's fields, its extension base's first
    function _all_fields(types, key)
        chain = []
        k = key
        while k != "" and has(types.types, k) and types.types[k].kind = "complex"
            if contains(chain, k) or count(chain) > 50 then
                error "soap: the type " + key + " extends itself"
            end if
            append(chain, k)
            k = types.types[k].base
        end while
        out = []
        for i = count(chain) - 1 to 0 step -1
            for each f in types.types[chain[i]].fields
                append(out, f)
            next
        next
        return out
    end function

    ' a complex type's attributes, its extension base's first
    function _all_attrs(types, key)
        chain = []
        k = key
        while k != "" and has(types.types, k) and types.types[k].kind = "complex" and count(chain) < 50
            append(chain, k)
            k = types.types[k].base
        end while
        out = []
        for i = count(chain) - 1 to 0 step -1
            for each a in types.types[chain[i]].attrs
                append(out, a)
            next
        next
        return out
    end function

    function _svc_call(operation, args)
        return invoke(this, operation, args)
    end function


    ' -- a call made from the schema, and its answer read by it (§2.2) --

    ' Call `operation` of a service from soap.service: `args` the input's
    ' children as a record (any order; sent in the schema's, each name
    ' qualified as the schema says), the answer the output's children as a
    ' record of values of their schema types. svc.call(operation, args) is
    ' the same. Options: header (Header blocks for this call only).
    function invoke(svc, operation, args, options = nothing)
        if not is_record(svc) or not has(svc, "operations") then
            error "soap.invoke expects a service from soap.service first"
        end if
        op = unknown
        names = []
        for each o in svc.operations
            append(names, o.name)
            if o.name = operation then
                op = o
            end if
        next
        if is_unknown(op) then
            error "soap: the service has no operation '" + string(operation) + "'; its operations are " + join(names, ", ")
        end if
        header = []
        if is_record(options) then
            for each k in keys(options)
                if k = "header" then
                    header = _header_blocks(options.header, "soap.invoke")
                else
                    error "soap.invoke: unknown option '" + k + "' (the option is: header)"
                end if
            next
        end if
        body = _out_parts(svc.types, op, args)
        c = svc.client
        req = { method: "POST", url: c.endpoint, headers: http_headers(c, op.action),
                body: envelope(c, body, header), timeout: c.timeout }
        resp = webclient.request(req)
        r = _reply_body(c, resp.status, resp.body)
        got = _in_parts(svc.types, op, r)
        for each n in keys(got.notes)
            warning("soap: " + n)
        next
        return got.v
    end function

    ' the body's XML: one part takes `args` as its element's content; several
    ' a record of parts by name
    function _out_parts(tb, op, args)
        parts = op.input
        if count(parts) = 0 then
            return ""
        end if
        if count(parts) = 1 then
            return _out_element(tb, parts[0].element, args, op.name)
        end if
        if not is_record(args) then
            error "soap: " + op.name + " takes " + string(count(parts)) + " parts, so its arguments are a record of them by name"
        end if
        out = ""
        for each k in keys(args)
            found = false
            for each p in parts
                if p.name = k then
                    found = true
                end if
            next
            if not found then
                error "soap: " + op.name + " has no part '" + k + "'"
            end if
        next
        for each p in parts
            out = out + _out_element(tb, p.element, args[p.name], op.name + "." + p.name)
        next
        return out
    end function

    function _out_element(tb, key, value, path)
        e = tb.elements[key]
        v = value
        if (is_unknown(v) or is_nothing(v)) and not e.nillable and _is_complex(tb, e.type) then
            ' an operation that takes nothing is called with nothing
            v = {}
        end if
        return _out_tag(tb, e.name, e.ns, e.type, e.nillable, v, path, "")
    end function

    function _is_complex(tb, key)
        return not _is_builtin(key) and has(tb.types, key) and tb.types[key].kind = "complex"
    end function

    ' one element: its namespace the default (xmlns="..."), declared where
    ' it differs from its parent's, so no prefix is ever chosen
    function _out_tag(tb, name, ns, tkey, nillable, value, path, parent_ns)
        decl = ""
        if ns != parent_ns then
            decl = " xmlns=\"" + escape(ns) + "\""
        end if
        if is_unknown(value) or is_nothing(value) then
            if not nillable then
                error "soap: " + path + " is absent, and the WSDL says it cannot be nil"
            end if
            return "<" + name + decl + " xsi:nil=\"true\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"/>"
        end if
        r = _out_content(tb, tkey, value, path, ns)
        return "<" + name + decl + r.attrs + ">" + r.text + "</" + name + ">"
    end function

    ' an element's content by its type: { text, attrs }, both XML
    function _out_content(tb, tkey, value, path, ns)
        if _is_builtin(tkey) or not has(tb.types, tkey) or tb.types[tkey].kind = "simple" then
            return { text: escape(_out_simple(tb, tkey, value, path)), attrs: "" }
        end if
        t = tb.types[tkey]
        rec = value
        if t.value != "" and not is_record(value) then
            rec = { "#value": value }
        end if
        if not is_record(rec) then
            error "soap: " + path + " is " + _kind_words(value) + ", and the WSDL makes it a record of: " + join(_field_names(tb, tkey), ", ")
        end if
        fields = _all_fields(tb, tkey)
        attrs = _all_attrs(tb, tkey)
        known = ["#value", "#any"]
        for each f in fields
            append(known, f.name)
        next
        for each a in attrs
            append(known, "@" + a.name)
        next
        for each k in keys(rec)
            if not contains(known, k) then
                error "soap: " + path + " has a field '" + k + "', which the WSDL does not; its fields are " + join(_field_names(tb, tkey), ", ") + _near(k, known)
            end if
        next
        ' attributes
        at = ""
        n = 0
        for each a in attrs
            k = "@" + a.name
            if has(rec, k) and not is_unknown(rec[k]) and not is_nothing(rec[k]) then
                text = escape(_out_simple(tb, a.type, rec[k], path + "." + k))
                if a.ns = "" then
                    at = at + " " + a.name + "=\"" + text + "\""
                else
                    at = at + " xmlns:a" + string(n) + "=\"" + escape(a.ns) + "\" a" + string(n) + ":" + a.name + "=\"" + text + "\""
                    n = n + 1
                end if
            else if a.required then
                error "soap: " + path + " needs its attribute '" + k + "' (required by the WSDL)"
            end if
        next
        if t.value != "" or _value_type(tb, tkey) != "" then
            vt = _value_type(tb, tkey)
            return { text: escape(_out_simple(tb, vt, default(rec["#value"], ""), path)), attrs: at }
        end if
        ' a choice gives one of its alternatives
        chosen = {}
        for each f in fields
            if f.choice > 0 and has(rec, f.name) and not is_unknown(rec[f.name]) then
                ck = string(f.choice)
                if has(chosen, ck) then
                    error "soap: " + path + " gives both '" + chosen[ck] + "' and '" + f.name + "', which are a choice: give one"
                end if
                chosen[ck] = f.name
            end if
        next
        text = ""
        for each f in fields
            if f.name = "#any" then
                if has(rec, "#any") then
                    xs = rec["#any"]
                    if is_string(xs) then
                        xs = [xs]
                    end if
                    for each x in xs
                        text = text + x
                    next
                end if
            else
                fname = f.name
                fns = f.ns
                ftype = f.type
                fnil = f.nillable
                if f.element != "" then
                    ge = tb.elements[f.element]
                    ftype = ge.type
                    fnil = ge.nillable
                end if
                fpath = path + "." + fname
                present = has(rec, fname) and not is_nothing(rec[fname])
                v = rec[fname] if present else unknown
                if not present or (is_unknown(v) and not fnil) then
                    if f.min > 0 and f.choice = 0 then
                        error "soap: " + fpath + " is required by the WSDL, and is not given"
                    end if
                else if f.max != 1 then
                    items = v if is_array(v) else [v]
                    if count(items) < f.min then
                        error "soap: " + fpath + " has " + string(count(items)) + " items; the WSDL needs at least " + string(f.min)
                    end if
                    if f.max > 0 and count(items) > f.max then
                        error "soap: " + fpath + " has " + string(count(items)) + " items; the WSDL allows at most " + string(f.max)
                    end if
                    i = 0
                    for each one in items
                        text = text + _out_tag(tb, fname, fns, ftype, fnil, one, fpath + "[" + string(i) + "]", ns)
                        i = i + 1
                    next
                else
                    if is_array(v) and not _is_list(tb, ftype) then
                        error "soap: " + fpath + " is an array, and the WSDL allows one " + fname
                    end if
                    text = text + _out_tag(tb, fname, fns, ftype, fnil, v, fpath, ns)
                end if
            end if
        next
        return { text: text, attrs: at }
    end function

    ' a complex type with simple content: its value's type ("" otherwise)
    function _value_type(tb, key)
        k = key
        for i = 1 to 20
            if _is_builtin(k) or not has(tb.types, k) or tb.types[k].kind = "simple" then
                return k if i > 1 else ""
            end if
            if tb.types[k].value = "" then
                return ""
            end if
            k = tb.types[k].value
        next
        return ""
    end function

    function _is_list(tb, key)
        return not _is_builtin(key) and has(tb.types, key) and tb.types[key].kind = "simple" and tb.types[key].list != ""
    end function

    function _field_names(tb, key)
        out = []
        for each f in _all_fields(tb, key)
            if f.name != "#any" then
                append(out, f.name)
            end if
        next
        for each a in _all_attrs(tb, key)
            append(out, "@" + a.name)
        next
        return out
    end function

    ' " -- did you mean 'x'?" for a name differing only in case
    function _near(k, known)
        for each n in known
            if lower(n) = lower(k) then
                return " -- did you mean '" + n + "'?"
            end if
        next
        return ""
    end function

    function _kind_words(v)
        if is_array(v) then
            return "an array"
        end if
        if is_record(v) then
            return "a record"
        end if
        return "a " + type(v)
    end function

    ' a simple value as the text of its type, checked: a built-in's, a
    ' restriction's (its values, if it lists them), a list's items
    function _out_simple(tb, key, value, path)
        if _is_builtin(key) then
            return _xsd_text(_local(key), value, path)
        end if
        if not has(tb.types, key) then
            error "soap: " + path + "'s type " + key + " is not defined"
        end if
        t = tb.types[key]
        if t.kind = "complex" then
            vt = _value_type(tb, key)
            if vt = "" then
                error "soap: " + path + " is a value, and the WSDL makes it a record of: " + join(_field_names(tb, key), ", ")
            end if
            return _out_simple(tb, vt, value, path)
        end if
        if t.list != "" then
            items = value if is_array(value) else [value]
            out = []
            for each one in items
                append(out, _out_simple(tb, t.list, one, path))
            next
            return join(out, " ")
        end if
        text = _out_simple(tb, t.base, value, path)
        if count(t.enum) > 0 and not contains(t.enum, text) then
            error "soap: " + path + " is '" + text + "', and the WSDL allows only " + join(t.enum, ", ")
        end if
        return text
    end function

    function _int_types()
        return { integer: [], int: [-2147483648, 2147483647], long: [-9223372036854775807 - 1, 9223372036854775807],
                 short: [-32768, 32767], byte: [-128, 127], unsignedLong: [0, 18446744073709551615],
                 unsignedInt: [0, 4294967295], unsignedShort: [0, 65535], unsignedByte: [0, 255],
                 nonNegativeInteger: [0], positiveInteger: [1], nonPositiveInteger: [unknown, 0],
                 negativeInteger: [unknown, -1] }
    end function

    ' a value as the text of an XML Schema built-in type, or refused
    function _xsd_text(t, v, path)
        if is_record(v) or is_array(v) then
            error "soap: " + path + " is " + _kind_words(v) + ", and the WSDL makes it an xs:" + t
        end if
        ints = _int_types()
        if has(ints, t) or t = "decimal" or t = "float" or t = "double" then
            n = v
            if is_string(v) then
                if is_unknown(match(trim(v), regex("^[+-]?([0-9]+(\\.[0-9]*)?|\\.[0-9]+)([eE][+-]?[0-9]+)?$|^-?INF$|^NaN$"))) then
                    error "soap: " + path + " is '" + v + "', which is not a number (xs:" + t + ")"
                end if
                n = number(replace(trim(v), "INF", "inf"))
            end if
            if not is_number(n) then
                error "soap: " + path + " is a " + type(v) + ", and the WSDL makes it an xs:" + t
            end if
            if t = "float" or t = "double" then
                if string(n) = "inf" then
                    return "INF"
                else if string(n) = "-inf" then
                    return "-INF"
                else if string(n) = "nan" then
                    return "NaN"
                end if
                return string(n)
            end if
            if string(n) = "inf" or string(n) = "-inf" or string(n) = "nan" then
                error "soap: " + path + " is " + string(n) + ", which an xs:" + t + " cannot be"
            end if
            if t = "decimal" then
                return _plain_number(n)
            end if
            if n != floor(n) then
                error "soap: " + path + " is " + string(n) + ", and an xs:" + t + " is a whole number"
            end if
            r = ints[t]
            if (count(r) > 0 and not is_unknown(r[0]) and n < r[0]) or (count(r) > 1 and n > r[1]) then
                error "soap: " + path + " is " + _plain_number(n) + ", outside an xs:" + t + "'s range"
            end if
            return _plain_number(n)
        end if
        if t = "boolean" then
            if type(v) = "boolean" then
                return "true" if v else "false"
            end if
            if v = "true" or v = "1" then
                return "true"
            end if
            if v = "false" or v = "0" then
                return "false"
            end if
            error "soap: " + path + " is " + string(v) + ", and an xs:boolean is true or false"
        end if
        if t = "date" or t = "dateTime" or t = "time" then
            d = v
            if is_string(v) then
                d = _read_instant(t, v, path, {}).v
            end if
            if type(d) != "datetime" then
                error "soap: " + path + " is a " + type(v) + ", and the WSDL makes it an xs:" + t
            end if
            return _instant_text(t, d, path)
        end if
        if t = "duration" then
            if type(v) = "duration" then
                return _iso_duration(v, path)
            end if
            if is_string(v) and not is_unknown(match(v, regex("^-?P(?=\\d|T\\d)(\\d+Y)?(\\d+M)?(\\d+W)?(\\d+D)?(T(\\d+H)?(\\d+M)?(\\d+(\\.\\d+)?S)?)?$"))) then
                return v
            end if
            error "soap: " + path + " is " + string(v) + ", and an xs:duration is a duration (or ISO 8601 text, such as P1DT2H)"
        end if
        if t = "base64Binary" then
            return base64_encode(string(v))
        end if
        if t = "hexBinary" then
            return hex_encode(string(v))
        end if
        return string(v)
    end function

    ' a number in plain decimal digits, never an exponent (xs:decimal has none)
    function _plain_number(n)
        s = string(n)
        e = find(lower(s), "e")
        if is_nothing(e) then
            return s
        end if
        mant = left(s, e)
        ex = number(mid(s, e + 1))
        neg = starts_with(mant, "-")
        if neg then
            mant = mid(mant, 1)
        end if
        dot = find(mant, ".")
        digits = mant
        point = len(mant)
        if not is_nothing(dot) then
            digits = left(mant, dot) + mid(mant, dot + 1)
            point = dot
        end if
        point = point + ex
        if point <= 0 then
            out = "0." + repeat("0", -point) + digits
        else if point >= len(digits) then
            out = digits + repeat("0", point - len(digits))
        else
            out = left(digits, point) + "." + mid(digits, point)
        end if
        return ("-" if neg else "") + out
    end function

    function _two(n)
        return right("0" + string(n), 2)
    end function

    function _instant_text(t, d, path)
        dpart = ""
        if not is_unknown(d.year) then
            dpart = right("000" + string(d.year), 4) + "-" + _two(d.month) + "-" + _two(d.day)
        end if
        tpart = "00:00:00"
        if not is_unknown(d.hour) then
            tpart = _two(d.hour) + ":" + _two(default(d.minute, 0)) + ":" + _two(default(d.second, 0))
        end if
        if t = "date" then
            if dpart = "" then
                error "soap: " + path + " is a time of day, and the WSDL makes it an xs:date"
            end if
            return dpart
        end if
        if t = "time" then
            return tpart
        end if
        if dpart = "" then
            error "soap: " + path + " is a time of day, and the WSDL makes it an xs:dateTime"
        end if
        return dpart + "T" + tpart + "Z"
    end function

    ' a duration as ISO 8601's PnYnMnDTnHnMnS
    function _iso_duration(d, path)
        parts = [d.years, d.months, d.weeks * 7 + d.days, d.hours, d.minutes, d.seconds]
        neg = false
        pos = false
        for each p in parts
            if p < 0 then
                neg = true
            else if p > 0 then
                pos = true
            end if
        next
        if neg and pos then
            error "soap: " + path + " is " + string(d) + ", which mixes signs; an xs:duration has one"
        end if
        units = ["Y", "M", "D", "H", "M", "S"]
        out = "P"
        for i = 0 to 2
            if parts[i] != 0 then
                out = out + string(abs(parts[i])) + units[i]
            end if
        next
        tp = ""
        for i = 3 to 5
            if parts[i] != 0 then
                tp = tp + string(abs(parts[i])) + units[i]
            end if
        next
        if tp != "" then
            out = out + "T" + tp
        end if
        if out = "P" then
            out = "PT0S"
        end if
        return ("-" if neg else "") + out
    end function

    ' -- the answer --

    function _in_parts(tb, op, r)
        notes = {}
        parts = op.output
        if count(parts) = 0 then
            return { v: nothing, notes: notes }
        end if
        kids = []
        for each k in r.body.children
            if is_record(k) then
                append(kids, k)
            end if
        next
        if count(parts) = 1 then
            if count(kids) = 0 then
                return { v: unknown, notes: notes }
            end if
            return _in_element(tb, parts[0].element, kids[0], op.name, r.scope)
        end if
        out = {}
        for each p in parts
            e = tb.elements[p.element]
            out[p.name] = unknown
            for each k in kids
                if k.name = e.name and default(k.ns, "") = e.ns then
                    g = _in_element(tb, p.element, k, op.name + "." + p.name, r.scope)
                    out[p.name] = g.v
                    notes = _notes(notes, g.notes)
                end if
            next
        next
        return { v: out, notes: notes }
    end function

    function _notes(a, b)
        out = a
        for each k in keys(b)
            out[k] = true
        next
        return out
    end function

    function _in_element(tb, key, node, path, scope)
        e = tb.elements[key]
        if node.name != e.name or default(node.ns, "") != e.ns then
            error "soap: " + path + " answered <" + node.qname + "> in {" + default(node.ns, "") + "}, where the WSDL says {" + e.ns + "}" + e.name
        end if
        return _in_value(tb, e.type, node, path, scope)
    end function

    ' a node's content by its type: { v, notes }
    function _in_value(tb, tkey, node, path, outer)
        scope = _scope(outer, node)
        notes = {}
        if _is_nil(node) then
            return { v: unknown, notes: notes }
        end if
        k = tkey
        ' xsi:type names a derived type the answer is of
        for each a in keys(node.attrs)
            if a = "type" or ends_with(a, ":type") then
                p = "" if a = "type" else left(a, len(a) - 5)
                if a != "type" and default(scope[p], "") = "http://www.w3.org/2001/XMLSchema-instance" then
                    k2 = _qname(scope, node.attrs[a], "the answer")
                    if has(tb.types, k2) or _is_builtin(k2) then
                        k = k2
                    else
                        notes[path + " says it is of type " + k2 + ", which the WSDL does not reach; it was read as " + tkey] = true
                    end if
                end if
            end if
        next
        if _is_builtin(k) or not has(tb.types, k) or tb.types[k].kind = "simple" then
            return _in_simple(tb, k, _text_of(node), path)
        end if
        t = tb.types[k]
        out = {}
        for each a in _all_attrs(tb, k)
            av = unknown
            for each an in keys(node.attrs)
                if an = a.name or ends_with(an, ":" + a.name) then
                    if not starts_with(an, "xmlns") then
                        g = _in_simple(tb, a.type, node.attrs[an], path + ".@" + a.name)
                        av = g.v
                        notes = _notes(notes, g.notes)
                    end if
                end if
            next
            out["@" + a.name] = av
        next
        if _value_type(tb, k) != "" then
            g = _in_simple(tb, _value_type(tb, k), _text_of(node), path)
            out["#value"] = g.v
            return { v: out, notes: _notes(notes, g.notes) }
        end if
        kids = []
        for each c in node.children
            if is_record(c) then
                append(kids, c)
            end if
        next
        used = []
        for each c in kids
            append(used, false)
        next
        has_any = false
        for each f in _all_fields(tb, k)
            if f.name = "#any" then
                has_any = true
            else
                ftype = f.type
                if f.element != "" then
                    ftype = tb.elements[f.element].type
                end if
                vals = []
                for i = 0 to count(kids) - 1
                    c = kids[i]
                    if not used[i] and c.name = f.name and default(c.ns, "") = f.ns then
                        used[i] = true
                        g = _in_value(tb, ftype, c, path + "." + f.name, scope)
                        append(vals, g.v)
                        notes = _notes(notes, g.notes)
                    end if
                next
                if f.max != 1 then
                    out[f.name] = vals
                else if count(vals) = 0 then
                    out[f.name] = unknown
                else
                    if count(vals) > 1 then
                        error "soap: " + path + " answered " + string(count(vals)) + " <" + f.name + ">, where the WSDL allows one"
                    end if
                    out[f.name] = vals[0]
                end if
            end if
        next
        extra = []
        for i = 0 to count(kids) - 1
            if not used[i] then
                append(extra, kids[i])
            end if
        next
        if has_any then
            xs = []
            for each c in extra
                append(xs, xml.encode(c))
            next
            out["#any"] = xs
        else
            for each c in extra
                notes[path + " answered <" + c.qname + ">, which the WSDL does not declare; it was left out"] = true
            next
        end if
        return { v: out, notes: notes }
    end function

    function _in_simple(tb, key, text, path)
        if _is_builtin(key) then
            return _xsd_value(_local(key), text, path)
        end if
        if not has(tb.types, key) then
            return { v: text, notes: {} }
        end if
        t = tb.types[key]
        if t.kind = "complex" then
            return _in_simple(tb, _value_type(tb, key), text, path)
        end if
        if t.list != "" then
            out = []
            notes = {}
            for each one in split(trim(replace(replace(text, "\n", " "), "\t", " ")), " ")
                if one != "" then
                    g = _in_simple(tb, t.list, one, path)
                    append(out, g.v)
                    notes = _notes(notes, g.notes)
                end if
            next
            return { v: out, notes: notes }
        end if
        g = _in_simple(tb, t.base, text, path)
        if count(t.enum) > 0 and not contains(t.enum, trim(text)) then
            g.notes[path + " answered '" + trim(text) + "', which is not one of the WSDL's " + join(t.enum, ", ")] = true
        end if
        return g
    end function

    ' text of an XML Schema built-in type as a value: { v, notes }, or raised
    function _xsd_value(t, text, path)
        notes = {}
        s = trim(text)
        bad = "soap: " + path + " answered '" + _brief(text) + "', which is not an xs:" + t
        ints = _int_types()
        if has(ints, t) then
            if is_unknown(match(s, regex("^[+-]?[0-9]+$"))) then
                error bad
            end if
            n = number(s)
            if string(n) != _plain_number(n) or contains(string(n), "e") then
                notes[path + " is " + s + ", past what a whole number holds exactly; it was read as " + string(n)] = true
            end if
            return { v: n, notes: notes }
        end if
        if t = "decimal" then
            if is_unknown(match(s, regex("^[+-]?([0-9]+(\\.[0-9]*)?|\\.[0-9]+)$"))) then
                error bad
            end if
            return { v: number(s), notes: notes }
        end if
        if t = "float" or t = "double" then
            if s = "INF" or s = "+INF" then
                return { v: number("inf"), notes: notes }
            end if
            if s = "-INF" then
                return { v: number("-inf"), notes: notes }
            end if
            if s = "NaN" then
                return { v: number("nan"), notes: notes }
            end if
            if is_unknown(match(s, regex("^[+-]?([0-9]+(\\.[0-9]*)?|\\.[0-9]+)([eE][+-]?[0-9]+)?$"))) then
                error bad
            end if
            return { v: number(s) * 1e0, notes: notes }
        end if
        if t = "boolean" then
            if s = "true" or s = "1" then
                return { v: true, notes: notes }
            end if
            if s = "false" or s = "0" then
                return { v: false, notes: notes }
            end if
            error bad
        end if
        if t = "date" or t = "dateTime" or t = "time" then
            return _read_instant(t, s, path, notes)
        end if
        if t = "duration" then
            return _read_duration(s, path, notes)
        end if
        if t = "base64Binary" then
            on error goto next
            b = base64_decode(replace(replace(replace(s, "\n", ""), "\r", ""), " ", ""))
            if error then
                error.clear()
                error bad
            end if
            return { v: b, notes: notes }
        end if
        if t = "hexBinary" then
            on error goto next
            b = hex_decode(lower(s))
            if error then
                error.clear()
                error bad
            end if
            return { v: b, notes: notes }
        end if
        ' text: string, token, anyURI, QName and the rest, exactly as sent
        return { v: text, notes: notes }
    end function

    ' xs:date, xs:dateTime, xs:time: gBASIC's times stop at whole seconds,
    ' so a fraction is cut and said; a dateTime with no offset is read as
    ' UTC and said; a date's or a time's zone is dropped
    function _read_instant(t, s, path, notes)
        pat = "^(-?[0-9]{4,})-([0-9]{2})-([0-9]{2})(Z|[+-][0-9]{2}:[0-9]{2})?$"
        if t = "dateTime" then
            pat = "^(-?[0-9]{4,}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2})(\\.[0-9]+)?(Z|[+-][0-9]{2}:[0-9]{2})?$"
        else if t = "time" then
            pat = "^([0-9]{2}:[0-9]{2}:[0-9]{2})(\\.[0-9]+)?(Z|[+-][0-9]{2}:[0-9]{2})?$"
        end if
        m = match(s, regex(pat))
        if is_unknown(m) then
            error "soap: " + path + " is '" + _brief(s) + "', which is not an xs:" + t
        end if
        g = m.groups
        on error goto next
        if t = "date" then
            v = {date}(g[0] + "-" + g[1] + "-" + g[2])
        else if t = "time" then
            if default(g[1], "") != "" then
                notes[path + " has a fraction of a second (" + g[1] + "), which was cut: gBASIC's times stop at whole seconds"] = true
            end if
            v = {time}g[0]
        else
            if default(g[1], "") != "" then
                notes[path + " has a fraction of a second (" + g[1] + "), which was cut: gBASIC's times stop at whole seconds"] = true
            end if
            zone = default(g[2], "")
            if zone = "" then
                notes[path + " is " + s + ", with no offset; it was read as UTC"] = true
            end if
            v = {datetime}(g[0] + zone)
        end if
        if error then
            msg = error.message
            error.clear()
            error "soap: " + path + " is '" + s + "', which is not an xs:" + t + " (" + msg + ")"
        end if
        return { v: v, notes: notes }
    end function

    function _read_duration(s, path, notes)
        m = match(s, regex("^(-)?P(?=[0-9]|T[0-9])(?:([0-9]+)Y)?(?:([0-9]+)M)?(?:([0-9]+)W)?(?:([0-9]+)D)?(?:T(?:([0-9]+)H)?(?:([0-9]+)M)?(?:([0-9]+)(\\.[0-9]+)?S)?)?$"))
        if is_unknown(m) then
            error "soap: " + path + " is '" + _brief(s) + "', which is not an xs:duration"
        end if
        g = m.groups
        names = ["", "years", "months", "weeks", "days", "hours", "minutes", "seconds"]
        sign = "-" if default(g[0], "") = "-" else ""
        words = []
        for i = 1 to 7
            if default(g[i], "") != "" and number(g[i]) != 0 then
                append(words, sign + g[i] + " " + names[i])
            end if
        next
        if default(g[8], "") != "" then
            notes[path + " has a fraction of a second (" + g[8] + "), which was cut: gBASIC's durations count whole seconds"] = true
        end if
        if count(words) = 0 then
            return { v: {duration}0, notes: notes }
        end if
        return { v: {duration}join(words, " "), notes: notes }
    end function


    ' -- INCREMENT 3: WS-SECURITY (docs/soap_design.md §3) --

    function _wsse()
        return "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-secext-1.0.xsd"
    end function

    function _wsu()
        return "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-utility-1.0.xsd"
    end function

    function _ds()
        return "http://www.w3.org/2000/09/xmldsig#"
    end function

    function _wss_profile(what)
        if what = "text" or what = "digest" then
            return "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-username-token-profile-1.0#Password" + ("Text" if what = "text" else "Digest")
        end if
        if what = "base64" then
            return "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-soap-message-security-1.0#Base64Binary"
        end if
        return "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-x509-token-profile-1.0#X509v3"
    end function

    ' the security option checked, its key read and its certificates parsed
    function _security(v)
        if is_unknown(v) or is_nothing(v) then
            return {}
        end if
        if not is_record(v) then
            error "soap: security is a record, such as { username: \"u\", password: \"p\" }"
        end if
        out = {}
        for each k in keys(v)
            x = v[k]
            if k = "username" or k = "password" then
                if not is_string(x) or x = "" then
                    error "soap: security's " + k + " is text, not empty"
                end if
                out[k] = x
            else if k = "password_type" then
                if x != "text" and x != "digest" then
                    error "soap: security's password_type is \"text\" or \"digest\", not " + string(x)
                end if
                out[k] = x
            else if k = "timestamp" then
                if not is_number(x) or x < 1 or x != floor(x) then
                    error "soap: security's timestamp is the whole seconds a message is good for, from 1"
                end if
                out[k] = x
            else if k = "sign" then
                out.sign = _sign_options(x)
            else if k = "verify" then
                out.verify = _certificate(x, "security's verify")
            else if k = "fixed_nonce" or k = "fixed_created" then
                ' for a test that compares a header with another's: never fresh
                out[k] = x
            else
                error "soap: security has no field '" + k + "' (its fields are: username, password, password_type, timestamp, sign, verify)"
            end if
        next
        if has(out, "username") != has(out, "password") then
            error "soap: security gives a " + ("username" if has(out, "username") else "password") + " without a " + ("password" if has(out, "username") else "username")
        end if
        if has(out, "password_type") and not has(out, "password") then
            error "soap: security's password_type is given with no password"
        end if
        return out
    end function

    function _certificate(x, what)
        on error goto next
        cert = x509_parse(x)
        if error then
            msg = error.message
            error.clear()
            error "soap: " + what + " is not an X.509 certificate (PEM text or DER): " + msg
        end if
        if cert.key_type != "rsa" then
            error "soap: " + what + "'s certificate has a " + cert.key_type + " key; WS-Security here signs and checks RSA"
        end if
        return cert
    end function

    function _sign_options(x)
        if not is_record(x) then
            error "soap: security's sign is a record: { key, certificate, digest }"
        end if
        o = { key: unknown, certificate: unknown, digest: "sha256" }
        for each k in keys(x)
            if k = "key" then
                o.key = x.key
            else if k = "certificate" then
                o.certificate = x.certificate
            else if k = "digest" then
                if x.digest = "sha1" then
                    error "soap: security's sign digest sha1 is refused: SHA-1 signatures are forgeable (sha256 or sha512)"
                end if
                if x.digest != "sha256" and x.digest != "sha512" then
                    error "soap: security's sign digest is \"sha256\" or \"sha512\", not " + string(x.digest)
                end if
                o.digest = x.digest
            else
                error "soap: security's sign has no field '" + k + "' (its fields are: key, certificate, digest)"
            end if
        next
        if is_unknown(o.key) or is_unknown(o.certificate) then
            error "soap: security's sign needs both its key and its certificate"
        end if
        if is_string(o.key) then
            o.key = rsa_from_pem(o.key)
        end if
        if not is_record(o.key) or not has(o.key, "d") then
            error "soap: security's sign key is an RSA private key, as rsa_from_pem reads one"
        end if
        o.certificate = _certificate(o.certificate, "security's sign certificate")
        if o.certificate.public_key.n != o.key.n or o.certificate.public_key.e != o.key.e then
            error "soap: security's sign key and certificate do not belong together (the certificate is for another key)"
        end if
        return o
    end function

    ' the envelope with its wsse:Security header: a Timestamp, the signing
    ' certificate, a UsernameToken and a Signature, in the order a receiver
    ' processes them
    function _secured_envelope(c, body, blocks)
        sec = c.security
        signing = has(sec, "sign")
        when = default(sec["fixed_created"], now())
        created = _instant_text("dateTime", when, "the time")
        inner = ""
        ttl = default(sec["timestamp"], 300 if signing else 0)
        if ttl > 0 then
            inner = inner + "<wsu:Timestamp wsu:Id=\"TS-1\"><wsu:Created>" + created + "</wsu:Created><wsu:Expires>" +
                    _instant_text("dateTime", when + {duration}ttl, "the time") + "</wsu:Expires></wsu:Timestamp>"
        end if
        if signing then
            inner = inner + "<wsse:BinarySecurityToken EncodingType=\"" + _wss_profile("base64") + "\" ValueType=\"" +
                    _wss_profile("x509") + "\" wsu:Id=\"X509-1\">" + base64_encode(sec.sign.certificate.der) + "</wsse:BinarySecurityToken>"
        end if
        if has(sec, "username") then
            inner = inner + _username_token(sec, created)
        end if
        must = "true" if c.version = "1.2" else "1"
        head = "<wsse:Security xmlns:wsse=\"" + _wsse() + "\" xmlns:wsu=\"" + _wsu() + "\" soap:mustUnderstand=\"" + must + "\">"
        if not signing then
            return _put_together(c, head + inner + "</wsse:Security>", blocks, "<soap:Body>", body)
        end if
        open_body = "<soap:Body xmlns:wsu=\"" + _wsu() + "\" wsu:Id=\"id-Body\">"
        doc = _put_together(c, head + inner + "</wsse:Security>", blocks, open_body, body)
        idattr = "{" + _wsu() + "}Id"
        refs = ["id-Body"]
        if ttl > 0 then
            append(refs, "TS-1")
        end if
        d = sec.sign.digest
        digest_uri = "http://www.w3.org/2001/04/xmlenc#" + d
        si = "<ds:SignedInfo><ds:CanonicalizationMethod Algorithm=\"http://www.w3.org/2001/10/xml-exc-c14n#\"/>" +
             "<ds:SignatureMethod Algorithm=\"http://www.w3.org/2001/04/xmldsig-more#rsa-" + d + "\"/>"
        for each id in refs
            canon = xml.canonicalize(doc, { id: id, id_attribute: idattr })
            si = si + "<ds:Reference URI=\"#" + id + "\"><ds:Transforms><ds:Transform Algorithm=\"http://www.w3.org/2001/10/xml-exc-c14n#\"/></ds:Transforms>" +
                 "<ds:DigestMethod Algorithm=\"" + digest_uri + "\"/><ds:DigestValue>" + base64_encode(_digest(d, canon)) + "</ds:DigestValue></ds:Reference>"
        next
        si = si + "</ds:SignedInfo>"
        sig = "<ds:Signature xmlns:ds=\"" + _ds() + "\" Id=\"SIG-1\">" + si + "<ds:SignatureValue>@@SIGNATURE@@</ds:SignatureValue>" +
              "<ds:KeyInfo><wsse:SecurityTokenReference><wsse:Reference URI=\"#X509-1\" ValueType=\"" + _wss_profile("x509") +
              "\"/></wsse:SecurityTokenReference></ds:KeyInfo></ds:Signature>"
        doc = _put_together(c, head + inner + sig + "</wsse:Security>", blocks, open_body, body)
        signed = xml.canonicalize(doc, { element: "SignedInfo", namespace: _ds() })
        return replace(doc, "@@SIGNATURE@@", base64_encode(rsa_sign(sec.sign.key, signed, d)))
    end function

    function _digest(d, text)
        if d = "sha512" then
            return sha512(text)
        end if
        if d = "sha1" then
            return sha1(text)
        end if
        return sha256(text)
    end function

    function _put_together(c, security, blocks, open_body, body)
        e = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        e = e + "<soap:Envelope xmlns:soap=\"" + _ns_of(c.version) + "\">"
        e = e + "<soap:Header>" + security + join(blocks, "") + "</soap:Header>"
        return e + open_body + body + "</soap:Body></soap:Envelope>"
    end function

    ' UsernameToken Profile 1.0: the password as text, or its digest,
    ' Base64(SHA-1(nonce + created + password)), with the nonce and the time
    function _username_token(sec, created)
        t = "<wsse:UsernameToken><wsse:Username>" + escape(sec.username) + "</wsse:Username>"
        if default(sec["password_type"], "text") = "text" then
            return t + "<wsse:Password Type=\"" + _wss_profile("text") + "\">" + escape(sec.password) + "</wsse:Password></wsse:UsernameToken>"
        end if
        nonce = default(sec["fixed_nonce"], random_bytes(16))
        d = base64_encode(sha1(nonce + created + sec.password))
        return t + "<wsse:Password Type=\"" + _wss_profile("digest") + "\">" + d + "</wsse:Password>" +
               "<wsse:Nonce EncodingType=\"" + _wss_profile("base64") + "\">" + base64_encode(nonce) + "</wsse:Nonce>" +
               "<wsu:Created>" + created + "</wsu:Created></wsse:UsernameToken>"
    end function


    ' -- an answer's signature, checked against the pinned certificate --

    function _refuse_answer(c, why)
        error "soap: the answer from " + c.endpoint + " " + why
    end function

    ' the answer's ds:Signature: its SignedInfo verified with the pinned
    ' certificate's key, each reference's digest recomputed, the Body among
    ' them (a signature over something else is how wrapping works), and a
    ' Timestamp not expired
    function _verify_answer(c, text, doc, body)
        pinned = c.security.verify
        if _holds(doc, "http://www.w3.org/2001/04/xmlenc#", "EncryptedData") then
            _refuse_answer(c, "is encrypted (xenc:EncryptedData), which is not read")
        end if
        header = _child(doc, "Header", doc.ns)
        sec = _child(header, "Security", _wsse())
        if is_unknown(sec) then
            _refuse_answer(c, "is not signed (it has no wsse:Security header), and security's verify asks that it be")
        end if
        sigs = _kids(sec, _ds(), "Signature")
        if count(sigs) = 0 then
            _refuse_answer(c, "is not signed (its wsse:Security has no ds:Signature), and security's verify asks that it be")
        end if
        if count(sigs) > 1 then
            _refuse_answer(c, "carries " + string(count(sigs)) + " signatures in its wsse:Security, which is not read")
        end if
        for each t in _kids(sec, _wsse(), "BinarySecurityToken")
            if base64_decode(trim(_text_of(t))) != pinned.der then
                _refuse_answer(c, "is signed with another certificate than the one security's verify pins")
            end if
        next
        si = _child(sigs[0], "SignedInfo", _ds())
        if is_unknown(si) then
            _refuse_answer(c, "has a ds:Signature with no ds:SignedInfo")
        end if
        cm = _alg(_child(si, "CanonicalizationMethod", _ds()))
        if cm != "http://www.w3.org/2001/10/xml-exc-c14n#" then
            _refuse_answer(c, "is signed after the canonicalization " + cm + ", and only Exclusive C14N 1.0 is read")
        end if
        sm = _alg(_child(si, "SignatureMethod", _ds()))
        hash = _hash_of(sm, "http://www.w3.org/2000/09/xmldsig#rsa-sha1", "http://www.w3.org/2001/04/xmldsig-more#rsa-")
        if hash = "" then
            _refuse_answer(c, "is signed by " + sm + ", and RSA with SHA-1, -256 or -512 is read")
        end if
        signed_ids = []
        for each r in _kids(si, _ds(), "Reference")
            uri = default(r.attrs["URI"], "")
            if not starts_with(uri, "#") then
                _refuse_answer(c, "has a signed reference '" + uri + "' that is not to an element of the message")
            end if
            for each tr in _kids(_child(r, "Transforms", _ds()), _ds(), "Transform")
                if default(tr.attrs["Algorithm"], "") != "http://www.w3.org/2001/10/xml-exc-c14n#" then
                    _refuse_answer(c, "has a signed reference transformed by " + default(tr.attrs["Algorithm"], "") + ", and only Exclusive C14N 1.0 is read")
                end if
            next
            dm = _alg(_child(r, "DigestMethod", _ds()))
            dh = _hash_of(dm, "http://www.w3.org/2000/09/xmldsig#sha1", "http://www.w3.org/2001/04/xmlenc#")
            if dh = "" then
                _refuse_answer(c, "has a reference digested by " + dm + ", and SHA-1, -256 or -512 is read")
            end if
            id = mid(uri, 1)
            canon = _canon_by_id(c, text, id)
            if base64_encode(_digest(dh, canon)) != trim(_text_of(_child(r, "DigestValue", _ds()))) then
                _refuse_answer(c, "was changed after it was signed: the element '" + id + "' is not what was signed")
            end if
            append(signed_ids, id)
        next
        body_id = ""
        for each a in keys(body.attrs)
            if a = "Id" or ends_with(a, ":Id") then
                body_id = body.attrs[a]
            end if
        next
        if body_id = "" or not contains(signed_ids, body_id) then
            _refuse_answer(c, "has a signature that does not cover its Body, so the Body is not what was signed")
        end if
        signed = xml.canonicalize(text, { element: "SignedInfo", namespace: _ds() })
        value = base64_decode(replace(replace(trim(_text_of(_child(sigs[0], "SignatureValue", _ds()))), "\n", ""), "\r", ""))
        if not rsa_verify(pinned.public_key, signed, value, hash) then
            _refuse_answer(c, "has a signature that does not verify with the certificate security's verify pins")
        end if
        ts = _child(sec, "Timestamp", _wsu())
        if not is_unknown(ts) then
            ex = _child(ts, "Expires", _wsu())
            if not is_unknown(ex) then
                when = _read_instant("dateTime", trim(_text_of(ex)), "the answer's Timestamp", {}).v
                if when < now() then
                    _refuse_answer(c, "expired at " + trim(_text_of(ex)) + " (its wsu:Timestamp)")
                end if
            end if
        end if
        return nothing
    end function

    ' an element's Algorithm, "" when the element is not there
    function _alg(node)
        if is_unknown(node) then
            return ""
        end if
        return default(node.attrs["Algorithm"], "")
    end function

    ' "sha1", "sha256" or "sha512" from an algorithm's URI, or ""
    function _hash_of(uri, sha1_uri, prefix)
        if uri = sha1_uri then
            return "sha1"
        end if
        if uri = prefix + "sha256" then
            return "sha256"
        end if
        if uri = prefix + "sha512" then
            return "sha512"
        end if
        return ""
    end function

    ' an element by its wsu:Id (or an unprefixed Id), canonical; one held
    ' twice is refused by xml.canonicalize, which is a wrapping's other form
    function _canon_by_id(c, text, id)
        on error goto next
        out = xml.canonicalize(text, { id: id, id_attribute: "{" + _wsu() + "}Id" })
        if not error then
            return out
        end if
        first = error.message
        error.clear()
        out = xml.canonicalize(text, { id: id, id_attribute: "Id" })
        if not error then
            return out
        end if
        error.clear()
        _refuse_answer(c, "has a signed reference to '" + id + "' that cannot be read: " + first)
    end function

    function _holds(node, ns, name)
        for each k in node.children
            if is_record(k) then
                if k.name = name and default(k.ns, "") = ns then
                    return true
                end if
                if _holds(k, ns, name) then
                    return true
                end if
            end if
        next
        return false
    end function

end library
