' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' A call made from a WSDL (docs/soap_design.md §2.2), by hand: what the
' calls differential cannot reach. Answers spyne never gives (the service's
' /raw, each with one thing to notice, each warning read by its words), the
' bytes a bare call of two parts sends, and every refusal made BEFORE
' anything is sent (the service records each request it is sent: none may
' be recorded). args[0] is the spyne service's port, args[1] where it
' records.
load soap

program main(args)
    g = { checks: 0, bad: 0 }
    port = args[0]
    rec = args[1]
    base = "http://127.0.0.1:" + port
    wsdl = base + "/soap11?wsdl"

    print "-- answers read by the WSDL's types"
    on warning goto next
    s = raw(wsdl, base, "offset")
    r = s.call("order", { o: { id: 1 } }).orderResult
    check("a dateTime's offset applied: a UTC instant", string(r.placed), "2027-01-02 01:04:05")
    check("a date's zone dropped", string(r.due), "2027-01-02")
    check("a time's zone dropped", string(r.at), "23:59:59")
    check("absent optional children are unknown", [is_unknown(r.id), is_unknown(r.items)], [true, true])
    check("and no warning", string(warning), "false")
    s = raw(wsdl, base, "months")
    r = s.call("order", { o: { id: 1 } }).orderResult
    check("a negative duration of years and months", string(r.wait), "-1 year -2 months -3 days -4 hours -5 minutes -6 seconds")
    check("-INF and NaN", [string(r.weight), string(r.ratio)], ["-inf", "nan"])
    s = raw(wsdl, base, "double")
    r = s.call("order", { o: { id: 1 } }).orderResult
    check("an xs:double is a double (an exact decimal would add to 0.3)", string(r.weight + r.ratio), "0.30000000000000004")
    s = raw(wsdl, base, "fraction")
    r = s.call("order", { o: { id: 1 } }).orderResult
    check("a fraction of a second is cut", string(r.placed), "2027-01-02 03:04:05")
    check("and said", warning.message, "soap: order.orderResult.placed has a fraction of a second (.1234567), which was cut: gBASIC's times stop at whole seconds")
    s = raw(wsdl, base, "nooffset")
    r = s.call("order", { o: { id: 1 } }).orderResult
    check("a dateTime with no offset is read as UTC", string(r.placed), "2027-01-02 03:04:05")
    check("and said", warning.message, "soap: order.orderResult.placed is 2027-01-02T03:04:05, with no offset; it was read as UTC")
    s = raw(wsdl, base, "enum")
    r = s.call("order", { o: { id: 1 } }).orderResult
    check("a value outside the enumeration is kept", r.color, "purple")
    check("and said", warning.message, "soap: order.orderResult.color answered 'purple', which is not one of the WSDL's red, green, blue")
    s = raw(wsdl, base, "extra")
    r = s.call("order", { o: { id: 1 } }).orderResult
    check("an element the WSDL lacks is left out", [r.id, has(r, "surprise")], [1, false])
    check("and said", warning.message, "soap: order.orderResult answered <t:surprise>, which the WSDL does not declare; it was left out")
    error.clear()
    s = raw(wsdl, base, "derived")
    r = s.call("order", { o: { id: 1 } }).orderResult
    check("xsi:type reads the derived type's fields", [r.id, r.reason], [9, "sub"])
    on warning print

    on error goto next
    s = raw(wsdl, base, "badint")
    r = s.call("order", { o: { id: 1 } })
    said("a value not of its type raises", error, "soap: order.orderResult.id answered '12x', which is not an xs:long")
    error.clear()
    s = raw(wsdl, base, "twice")
    r = s.call("order", { o: { id: 1 } })
    said("two where the WSDL allows one", error, "soap: order.orderResult answered 2 <id>, where the WSDL allows one")
    error.clear()
    s = raw(wsdl, base, "wrongroot")
    r = s.call("order", { o: { id: 1 } })
    said("an answer that is another element", error, "soap: order answered <other> in {urn:x}, where the WSDL says {urn:gbasic.soap.test}orderResponse")
    error.clear()
    on error stop

    print "-- a bare call of two parts: its bytes"
    b = soap.service({file}"tests/soap/wsdl/bare.wsdl", { endpoint: base + "/raw?case=empty" })
    r = b.call("send", { target: { "@rev": 3, iban: "DE00", name: "Ann", tag: ["x", "y"] }, count: 7 })
    check("an empty answer is unknown", is_unknown(r), true)
    sent = json_decode(read({file}join_path(rec, "empty.json")))
    check("the parts in the message's order, each element in its namespace, the choice's one, the attribute",
          contains(sent.body, "<soap:Body><count xmlns=\"urn:b\">7</count><target xmlns=\"urn:b\" rev=\"3\"><name>Ann</name><iban>DE00</iban><tag>x</tag><tag>y</tag></target></soap:Body>"), true)
    check("the action as the binding names it", sent.headers.soapaction, "\"urn:b#send\"")

    print "-- refused before anything is sent"
    b = soap.service({file}"tests/soap/wsdl/bare.wsdl", { endpoint: base + "/raw?case=refused" })
    on error goto next
    r = b.call("sned", {})
    said("an operation that is not there", error, "soap: the service has no operation 'sned'; its operations are send")
    error.clear()
    r = b.call("send", { count: 1, target: { "@rev": 1, name: "a", card: "c", iban: "i" } })
    said("both of a choice", error, "soap: send.target gives both 'card' and 'iban', which are a choice: give one")
    error.clear()
    r = b.call("send", { count: 1, target: { name: "a", card: "c" } })
    said("a required attribute", error, "soap: send.target needs its attribute '@rev' (required by the WSDL)")
    error.clear()
    r = b.call("send", { count: 1, target: { "@rev": 1, card: "c" } })
    said("a required child", error, "soap: send.target.name is required by the WSDL, and is not given")
    error.clear()
    r = b.call("send", { count: 1, target: { "@rev": 1, name: "a", card: "c", tag: ["1", "2", "3"] } })
    said("more than maxOccurs", error, "soap: send.target.tag has 3 items; the WSDL allows at most 2")
    error.clear()
    r = b.call("send", { count: 1, target: { "@rev": 1, Name: "a", card: "c" } })
    said("a field the WSDL lacks, with its near miss", error, "soap: send.target has a field 'Name', which the WSDL does not; its fields are name, card, iban, tag, @rev -- did you mean 'name'?")
    error.clear()
    r = b.call("send", { count: 1.5, target: { "@rev": 1, name: "a", card: "c" } })
    said("a fraction for an xs:int", error, "soap: send.count is 1.5, and an xs:int is a whole number")
    error.clear()
    r = b.call("send", { count: 3000000000, target: { "@rev": 1, name: "a", card: "c" } })
    said("outside an xs:int", error, "soap: send.count is 3000000000, outside an xs:int's range")
    error.clear()
    r = b.call("send", { count: "seven", target: { "@rev": 1, name: "a", card: "c" } })
    said("text that is not a number", error, "soap: send.count is 'seven', which is not a number (xs:int)")
    error.clear()
    r = b.call("send", { count: 1, targ: {} })
    said("a part that is not there", error, "soap: send has no part 'targ'")
    error.clear()
    r = b.call("send", { count: 1, target: "x" })
    said("text where a record is", error, "soap: send.target is a string, and the WSDL makes it a record of: name, card, iban, tag, @rev")
    error.clear()
    s = soap.service(wsdl, { endpoint: base + "/raw?case=refused" })
    r = s.call("order", { o: { color: "purple" } })
    said("a value outside the enumeration", error, "soap: order.o.color is 'purple', and the WSDL allows only red, green, blue")
    error.clear()
    r = s.call("order", { o: { items: { Item: [{ qty: 1 }] } } })
    said("a required child in an array's item", error, "soap: order.o.items.Item[0].sku is required by the WSDL, and is not given")
    error.clear()
    r = s.call("order", { o: { placed: "yesterday" } })
    said("text that is not a dateTime", error, "soap: order.o.placed is 'yesterday', which is not an xs:dateTime")
    error.clear()
    r = s.call("order", { o: { wait: {duration}"1 month" - {duration}"1 day" } })
    said("a duration of mixed signs", error, "soap: order.o.wait is 1 month -1 day, which mixes signs; an xs:duration has one")
    error.clear()
    r = s.call("order", { o: { rush: "yes" } })
    said("not a boolean", error, "soap: order.o.rush is yes, and an xs:boolean is true or false")
    error.clear()
    on error stop
    check("none of the refused calls was sent", exists(join_path(rec, "refused.json")), false)

    print "-- the forms of a value"
    s = soap.service(wsdl, { endpoint: base + "/raw?case=empty" })
    r = s.call("order", { o: { id: "+42", weight: 1e20, ratio: number("inf"), rush: "1", due: {datetime}"2027-05-06T07:08:09Z",
                               wait: {duration}0, count: number("4294967295") } })
    sent = json_decode(read({file}join_path(rec, "empty.json"))).body
    check("numeric text, a boolean's 1, a date from a datetime", contains(sent, "<id>42</id><count>4294967295</count><due>2027-05-06</due><wait>PT0S</wait><rush>true</rush><weight>1e+20</weight><ratio>INF</ratio>"), true)
    r = s.call("order", { o: { items: { Item: [{ sku: "a", price: 1e21 }] } } })
    sent = json_decode(read({file}join_path(rec, "empty.json"))).body
    check("an xs:decimal never written with an exponent", contains(sent, "<price>1000000000000000000000</price>"), true)
    r = s.call("order", { o: { items: { Item: [{ sku: "a", price: 1e-9 }] } } })
    sent = json_decode(read({file}join_path(rec, "empty.json"))).body
    check("nor a small one", contains(sent, "<price>0.000000001</price>"), true)
    r = soap.invoke(s, "order", { o: unknown }, { header: "<h:auth xmlns:h=\"urn:h\">t</h:auth>" })
    sent = json_decode(read({file}join_path(rec, "empty.json"))).body
    check("soap.invoke with a header; an absent nillable child sent as nil", contains(sent, "<soap:Header><h:auth xmlns:h=\"urn:h\">t</h:auth></soap:Header><soap:Body><order xmlns=\"urn:gbasic.soap.test\"><o xsi:nil=\"true\""), true)

    print ""
    print "checks: " + string(g.checks)
    print "mismatches: " + string(g.bad)
end program

' the service from the WSDL, its calls answered by the canned reply `case`
function raw(wsdl, base, case)
    return soap.service(wsdl, { endpoint: base + "/raw?case=" + case })
end function

' the statement before raised (`e`), with these words; `on error goto next`
' skips the rest of a statement that raises, so the call and the check are
' two statements
function said(what, e, words)
    g.checks = g.checks + 1
    if not e then
        g.bad = g.bad + 1
        print "MISMATCH " + what + ": nothing was raised"
        return nothing
    end if
    if e.message = words then
        print "ok   " + what
    else
        g.bad = g.bad + 1
        print "MISMATCH " + what + ": got " + e.message
    end if
    return nothing
end function

function check(what, got, want)
    g.checks = g.checks + 1
    if string(got) = string(want) then
        print "ok   " + what
    else
        g.bad = g.bad + 1
        print "MISMATCH " + what + ": got " + string(got) + ", want " + string(want)
    end if
    return nothing
end function
