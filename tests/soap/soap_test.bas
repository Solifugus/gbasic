' The soap client against spyne's services (tests/soap/service.py), SOAP 1.1
' and 1.2: every operation by hand, every reply a canned /raw case gives, and
' what was sent, read back from what /raw recorded. Then one ANSWER line a
' call, normalized, for tests/soap/zeep_oracle.py to hold to zeep's answers
' to the same calls. Self-checking; run by tests/run_soap.sh.
' usage: gbasic soap_test.bas PORT RECORD_DIR
load soap

function check(label, got, want)
    tally.checks = tally.checks + 1
    if type(got) = type(want) and string(got) = string(want) then
        print "ok   " + label
    else
        tally.mismatches = tally.mismatches + 1
        print "MISMATCH " + label + ": got " + string(got) + " (" + type(got) + "), want " + string(want) + " (" + type(want) + ")"
    end if
    return nothing
end function

function answer(version, op, value)
    print "ANSWER " + version + " " + op + " " + json_encode(value)
    return nothing
end function

' a call's answer, or its raise as { message, details }
function attempt(c, action, body)
    on error goto next
    r = soap.call(c, action, body, unknown)
    if error then
        return { raised: error.message, details: error.details }
    end if
    return { value: soap.values(r) }
end function

function el(name, content)
    return soap.element(name, content, { ns: "urn:gbasic.soap.test" })
end function

function recorded(dir, name)
    return decode(read({file}(dir + "/" + name + ".json")))
end function

program main(args)
    tally = { checks: 0, mismatches: 0 }
    base = "http://127.0.0.1:" + args[0]
    dir = args[1]
    texts = ["a<b", "x & y", "it's \"quoted\"", "  spaced  ", "ünïcödé €", "line\none", "]]>", ""]
    for each version in ["1.1", "1.2"]
        path = "/soap11"
        if version = "1.2" then
            path = "/soap12"
        end if
        c = soap.client(base + path, { version: version })
        print "-- SOAP " + version
        for each t, i in texts
            r = attempt(c, "echo", el("echo", { s: t }))
            check(version + " echo " + string(i) + " back exactly", r.value, { echoResult: t })
            answer(version, "echo" + string(i), r.value)
        next
        r = attempt(c, "add", el("add", { a: 2, b: 40 }))
        check(version + " add", r.value, { addResult: "42" })
        answer(version, "add", r.value)
        r = attempt(c, "quote", el("quote", { symbol: "ACME" }))
        check(version + " a complex answer", r.value, { quoteResult: { symbol: "ACME", price: "12.50", tags: { string: ["blue", "chip & dip"] } } })
        answer(version, "quote", r.value)
        r = attempt(c, "nothing", el("nothing", []))
        ' spyne leaves out a None result's element, so the wrapper is empty,
        ' and an empty element's content is ""
        check(version + " an answer left out: the empty wrapper's \"\"", r.value, "")
        answer(version, "nothing", r.value)
        r = attempt(c, "fail", el("fail", { kind: "client" }))
        check(version + " a fault raises", has(r, "raised"), true)
        check(version + "   its reason", r.details.reason, "bad input: client")
        check(version + "   the HTTP status", r.details.status, 500)
        check(version + "   and its detail, as XML", contains(r.details.detail, "kind client"), true)
        answer(version, "fail_client", { fault: r.details.fault, subfault: r.details.subfault, reason: r.details.reason, detail: contains(r.details.detail, "kind client") })
        r = attempt(c, "fail", el("fail", { kind: "server" }))
        check(version + " a server fault", r.details.reason, "the back end is down")
        answer(version, "fail_server", { fault: r.details.fault, subfault: r.details.subfault, reason: r.details.reason })
        ' the service's own schema refuses what it does not declare: the
        ' control that says it is validating, so the answers above are not
        ' a generous reading of a wrong envelope
        r = attempt(c, "add", el("add", { a: 2, b: 40, c: 1 }))
        check(version + " an element the schema lacks is refused by spyne", has(r, "raised"), true)
        r = attempt(c, "add", soap.element("add", { a: 2, b: 40 }, { ns: "urn:gbasic.soap.test", qualify: false }))
        check(version + " so are unqualified children, which this schema does not take", has(r, "raised"), true)
    next

    print ""
    print "-- what is sent, as /raw recorded it"
    c = soap.client(base + "/raw?case=empty", { version: "1.1", headers: { Authorization: "Basic dTpw" }, header: "<t:Token xmlns:t=\"urn:t\">abc</t:Token>" })
    r = soap.call(c, "urn:x#Op", el("Op", { v: "1" }), { header: ["<t:Trace xmlns:t=\"urn:t\">9</t:Trace>"] })
    check("an empty Body answers unknown", is_unknown(r), true)
    got = recorded(dir, "empty")
    check("1.1: SOAPAction quoted", got.headers.soapaction, "\"urn:x#Op\"")
    check("1.1: the content type", got.headers["content-type"], "text/xml; charset=utf-8")
    check("the client's HTTP headers", got.headers.authorization, "Basic dTpw")
    check("the envelope, the client's Header block then the call's", got.body, "<?xml version=\"1.0\" encoding=\"UTF-8\"?><soap:Envelope xmlns:soap=\"http://schemas.xmlsoap.org/soap/envelope/\"><soap:Header><t:Token xmlns:t=\"urn:t\">abc</t:Token><t:Trace xmlns:t=\"urn:t\">9</t:Trace></soap:Header><soap:Body><m:Op xmlns:m=\"urn:gbasic.soap.test\"><m:v>1</m:v></m:Op></soap:Body></soap:Envelope>")
    c12 = soap.client(base + "/raw?case=fault12", { version: "1.2" })
    r = attempt(c12, "urn:x#Op", el("Op", []))
    got = recorded(dir, "fault12")
    check("1.2: the action in the content type", got.headers["content-type"], "application/soap+xml; charset=utf-8; action=\"urn:x#Op\"")
    check("1.2: no SOAPAction header", has(got.headers, "soapaction"), false)
    check("a 1.2 fault: its code", r.details.fault, "e:Sender")
    check("  its subcode", r.details.subfault, "m:BadSymbol")
    check("  its reason", r.details.reason, "no such symbol")
    check("  its node", r.details.actor, "urn:edge")
    check("  its detail", r.details.detail, "<m:sym xmlns:m=\"urn:m\">ZZZ</m:sym>")
    check("  the message", r.raised, "soap.call: " + base + "/raw?case=fault12 answered a fault: e:Sender: no such symbol")

    print ""
    print "-- answers that are not what was asked, each said"
    function raw(case_, version)
        return attempt(soap.client(base + "/raw?case=" + case_, { version: version }), "a", "<x/>")
    end function
    check("an HTML 404", raw("html404", "1.1").raised, "soap.call: HTTP 404 from " + base + "/raw?case=html404, and not a SOAP envelope: <html><body><h1>Not Found</h1></body></html>")
    check("text that is not XML", raw("notxml", "1.1").raised, "soap.call: the answer from " + base + "/raw?case=notxml is not XML: this is not xml")
    check("a 1.2 envelope to a 1.1 client", raw("v12", "1.1").raised, "soap.call: " + base + "/raw?case=v12 answered a SOAP 1.2 envelope to a SOAP 1.1 request; give the client { version: \"1.2\" }")
    check("a fault with HTTP 200 is still a fault", raw("fault200", "1.1").details.reason, "at 200")
    check("an envelope with no Body", raw("nobody", "1.1").raised, "soap.call: the envelope from " + base + "/raw?case=nobody has no Body")
    check("XML that is not an envelope", raw("notenvelope", "1.1").raised, "soap.call: HTTP 200 from " + base + "/raw?case=notenvelope, and not a SOAP envelope: <answer>42</answer>")

    print ""
    print "-- refusals, each beside the call that works above"
    function bad_version()
        return soap.client(base, { version: "2" })
    end function
    function bad_option()
        return soap.client(base, { verison: "1.2" })
    end function
    function nul_value()
        return el("echo", { s: "a" + chr(0) })
    end function
    function bad_name()
        return el("1st", "x")
    end function
    function body_record()
        return soap.call(soap.client(base + "/soap11", unknown), "echo", { s: "x" }, unknown)
    end function
    function quoted_action()
        return soap.call(soap.client(base + "/soap11", unknown), "a\"b", "<x/>", unknown)
    end function
    function refusal(f)
        on error goto next
        x = f()
        if error then
            return error.message
        end if
        return "no refusal"
    end function
    check("a version there is none of", refusal(bad_version), "soap.client: version is \"1.1\" or \"1.2\", not 2")
    check("a misspelt option", refusal(bad_option), "soap.client: unknown option 'verison' (the options are: version, headers, header, timeout, security)")
    check("a NUL in a value", refusal(nul_value), "soap: a value holds a NUL byte, which XML cannot carry")
    check("an element name XML has no such", refusal(bad_name), "soap.element: '1st' is not an XML element name")
    check("a body that is not XML text", refusal(body_record), "soap.call: the body is XML text, such as soap.element makes, not record")
    check("an action holding a quote", refusal(quoted_action), "soap.call: the action cannot hold a quote or a line break")

    print "checks: " + string(tally.checks)
    print "mismatches: " + string(tally.mismatches)
end program
