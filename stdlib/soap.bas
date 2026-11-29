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
        c = { endpoint: endpoint, version: "1.1", headers: {}, header: [], timeout: 60 }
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
            else
                error "soap.client: unknown option '" + k + "' (the options are: version, headers, header, timeout)"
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
        return first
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
end library
