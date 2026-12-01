' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' soap.service reading WSDLs (docs/soap_design.md §2.1), by hand: what zeep
' cannot judge (an enumeration's values, which zeep does not read), the
' options choosing a port, text with and without a base, and each refusal
' by its words. args[0] is the spyne service's port.
load soap

program main(args)
    g = { checks: 0, bad: 0 }
    port = args[0]
    dir = "tests/soap/wsdl/"

    print "-- an enumeration's values, which zeep does not read"
    d = soap.describe(soap.service({file}(dir + "dotnet.wsdl"), { port: "BasicHttpBinding_ICustomerService" }))
    check("a named simple type's values", contains(d, "}status : string (Active|Suspended|Closed) [0..1]"), true)
    d = soap.describe(soap.service({file}(dir + "java.wsdl"), unknown))
    check("an anonymous attribute type's values", contains(d, "@{}status : string (ok|held) required"), true)
    check("a list type", contains(d, "{}codes : list of string [0..1]"), true)

    print "-- choosing a port"
    s = soap.service({file}(dir + "dotnet.wsdl"), { version: "1.2" })
    check("by version", [s.port, s.version, s.endpoint], ["WSHttpBinding_ICustomerService", "1.2", "http://vendor.example/CustomerService.svc/ws"])
    s = soap.service({file}(dir + "dotnet.wsdl"), { port: "BasicHttpBinding_ICustomerService" })
    check("by name", [s.port, s.version, s.client.version], ["BasicHttpBinding_ICustomerService", "1.1", "1.1"])
    s = soap.service({file}(dir + "java.wsdl"), { endpoint: "http://127.0.0.1:9/elsewhere" })
    check("one port taken without asking; the endpoint given instead of its address", [s.port, s.endpoint, s.client.endpoint],
          ["PaymentsPort", "http://127.0.0.1:9/elsewhere", "http://127.0.0.1:9/elsewhere"])
    check("the operations, by name and action", [s.operations[0].name, s.operations[0].action], ["submitPayment", ""])

    print "-- where its imports are"
    text = read({file}(dir + "relative.wsdl"))
    s = soap.service(text, { base: dir + "relative.wsdl" })
    check("text with a base reads its relative import", contains(soap.describe(s), "{urn:r}z : decimal [1..1]"), true)
    s = soap.service("http://127.0.0.1:" + port + "/files/dotnet.wsdl", { port: "BasicHttpBinding_ICustomerService" })
    check("a URL's relative imports are fetched beside it", count(s.operations), 2)

    print "-- refused"
    on error goto next
    x = soap.service({file}(dir + "dotnet.wsdl"), unknown)
    refused("two ports and no choice", error, "the WSDL has 2 SOAP ports, so say which with the option port or version: BasicHttpBinding_ICustomerService (SOAP 1.1), WSHttpBinding_ICustomerService (SOAP 1.2)")
    error.clear()
    x = soap.service({file}(dir + "dotnet.wsdl"), { port: "Nope" })
    refused("a port that is not there", error, "no port matches; the SOAP ports are BasicHttpBinding_ICustomerService (SOAP 1.1), WSHttpBinding_ICustomerService (SOAP 1.2)")
    error.clear()
    x = soap.service(text, unknown)
    refused("text with a relative import and no base", error, "the WSDL text imports 'relative_types.xsd', which is relative to nothing; give the option base (the WSDL's own URL or file)")
    error.clear()
    x = soap.service({file}(dir + "rpc.wsdl"), unknown)
    refused("rpc style", error, "operation op is rpc style, which is not read (document/literal is)")
    error.clear()
    x = soap.service({file}(dir + "encoded.wsdl"), unknown)
    refused("SOAP encoding", error, "operation op is SOAP-encoded (use=\"encoded\"), which is not read (literal is)")
    error.clear()
    x = soap.service({file}(dir + "missing.wsdl"), unknown)
    refused("a type not defined", error, "the type {urn:r}Nowhere is not defined in the WSDL or the schemas it imports")
    error.clear()
    x = soap.service({file}(dir + "construct.wsdl"), unknown)
    refused("a construct not read, with where", error, "xs:assert in the type {urn:r}Odd is not read (tests/soap/wsdl/construct.wsdl)")
    error.clear()
    x = soap.service({file}(dir + "prefix.wsdl"), unknown)
    refused("a prefix not declared", error, "the prefix 'zz' in 'zz:Thing' (tests/soap/wsdl/prefix.wsdl) is not declared")
    error.clear()
    x = soap.service({file}(dir + "wsdl20.wsdl"), unknown)
    refused("WSDL 2.0", error, "tests/soap/wsdl/wsdl20.wsdl is WSDL 2.0, which is not read (WSDL 1.1 is what services publish)")
    error.clear()
    x = soap.service({file}(dir + "nowhere.wsdl"), unknown)
    refused("a file that is not there", error, "there is no file tests/soap/wsdl/nowhere.wsdl")
    error.clear()
    x = soap.service("vendor.example/x.wsdl", unknown)
    refused("not a URL, a file or WSDL text", error, "'vendor.example/x.wsdl' is not a URL (http:// or https://), a {file}, or WSDL text")
    error.clear()
    x = soap.service({file}(dir + "java.wsdl"), { prot: "x" })
    refused("an unknown option", error, "unknown option 'prot' (the options are: port, version, endpoint, base, headers, header, timeout, security)")
    error.clear()
    x = soap.service("http://127.0.0.1:" + port + "/files/nowhere.wsdl", unknown)
    refused("a URL that answers 404", error, "HTTP 404 fetching http://127.0.0.1:" + port + "/files/nowhere.wsdl")
    error.clear()
    on error stop

    print ""
    print "checks: " + string(g.checks)
    print "mismatches: " + string(g.bad)
end program

' the statement before raised (`e`, its error), and its message is the
' words given; `on error goto next` skips the rest of a statement that
' raises, so the call and the check are two statements
function refused(what, e, words)
    g.checks = g.checks + 1
    if not e then
        g.bad = g.bad + 1
        print "MISMATCH " + what + ": nothing was raised"
        return nothing
    end if
    if e.message = "soap.service: " + words then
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
