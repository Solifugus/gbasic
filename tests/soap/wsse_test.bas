' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' WS-Security (docs/soap_design.md §3), the gBASIC side of tests/run_soap.sh's
' tier wsse. It sends UsernameTokens (with a fixed nonce and time, printed as
' TOKEN lines for the runner to hold to zeep's) and signed requests (recorded
' by the service as raw_<case>.json, for the runner to verify by xmlsec), and
' reads answers the service signed with python3-xmlsec: the good ones read,
' each bad one refused by its words. args: port, the service's record dir,
' the client's key and certificate, the service's certificate, another key.
load soap

program main(args)
    g = { checks: 0, bad: 0 }
    base = "http://127.0.0.1:" + args[0]
    rec = args[1]
    ckey = read({file}args[2])
    ccert = read({file}args[3])
    scert = read({file}args[4])
    okey = read({file}args[5])
    wsdl = base + "/soap11?wsdl"
    when = {datetime}"2027-01-02T03:04:05Z"

    print "-- UsernameToken, held to zeep's by the runner"
    for each kind in ["text", "digest"]
        s = soap.service(wsdl, { endpoint: base + "/raw?case=token_" + kind,
            security: { username: "acme", password: "s3 <cret>", password_type: kind,
                        fixed_nonce: "0123456789abcdef", fixed_created: when } })
        r = s.call("add", { a: 1, b: 2 })
        sent = json_decode(read({file}join_path(rec, "token_" + kind + ".json"))).body
        print "TOKEN " + kind + " " + xml.canonicalize(sent, { element: "UsernameToken", namespace: "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-secext-1.0.xsd" })
        check("the header must be understood (" + kind + ")", contains(sent, "<wsse:Security xmlns:wsse=\"http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-secext-1.0.xsd\" xmlns:wsu=\"http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-utility-1.0.xsd\" soap:mustUnderstand=\"1\">"), true)
        check("no Timestamp unless asked, when nothing is signed (" + kind + ")", contains(sent, "Timestamp"), false)
    next
    s = soap.service(wsdl, { endpoint: base + "/raw?case=fresh",
        security: { username: "acme", password: "pw", password_type: "digest" } })
    r = s.call("add", { a: 1, b: 2 })
    one = json_decode(read({file}join_path(rec, "fresh.json"))).body
    r = s.call("add", { a: 1, b: 2 })
    two = json_decode(read({file}join_path(rec, "fresh.json"))).body
    check("a fresh nonce each call", nonce_of(one) != nonce_of(two), true)
    print "DIGEST fresh pw"

    print "-- a Timestamp"
    s = soap.service(base + "/soap12?wsdl", { endpoint: base + "/raw?case=stamp", security: { timestamp: 90, fixed_created: when } })
    r = s.call("add", { a: 1, b: 2 })
    sent = json_decode(read({file}join_path(rec, "stamp.json"))).body
    check("Created and Expires, 90 seconds apart", contains(sent, "<wsu:Timestamp wsu:Id=\"TS-1\"><wsu:Created>2027-01-02T03:04:05Z</wsu:Created><wsu:Expires>2027-01-02T03:05:35Z</wsu:Expires></wsu:Timestamp>"), true)
    check("SOAP 1.2 says mustUnderstand=\"true\"", contains(sent, "soap:mustUnderstand=\"true\""), true)

    print "-- signed requests, verified by xmlsec in the runner"
    cases = [{ name: "sign256", security: { sign: { key: ckey, certificate: ccert } } },
             { name: "sign512", security: { sign: { key: rsa_from_pem(ckey), certificate: ccert, digest: "sha512" }, timestamp: 60 } },
             { name: "signuser", security: { sign: { key: ckey, certificate: ccert }, username: "acme", password: "pw", password_type: "digest" } }]
    for each cs in cases
        s = soap.service(wsdl, { endpoint: base + "/raw?case=" + cs.name, security: cs.security })
        r = s.call("echo", { s: "signed & sealed" })
        print "SIGNED " + cs.name
    next
    s = soap.service(base + "/soap12?wsdl", { endpoint: base + "/raw?case=sign12", security: { sign: { key: ckey, certificate: ccert } } })
    r = s.call("echo", { s: "twelve" })
    print "SIGNED sign12"
    sent = json_decode(read({file}join_path(rec, "sign256.json"))).body
    check("signing adds a Timestamp of 300 seconds", contains(sent, "<wsu:Timestamp wsu:Id=\"TS-1\">"), true)
    check("in order: Timestamp, certificate, Signature",
          find(sent, "<wsu:Timestamp") < find(sent, "<wsse:BinarySecurityToken") and find(sent, "<wsse:BinarySecurityToken") < find(sent, "<ds:Signature"), true)

    print "-- signed answers, read by the pinned certificate"
    on error goto next
    for each case in ["ok", "sha1"]
        s = soap.service(wsdl, { endpoint: base + "/signed?case=" + case, security: { verify: scert } })
        r = s.call("add", { a: 2, b: 40 })
        check("a signed answer read (" + case + ")", string(r), "{\"addResult\":42}")
    next
    refusals = [["tampered", "was changed after it was signed: the element 'Body-9' is not what was signed"],
                ["tsonly", "has a signature that does not cover its Body, so the Body is not what was signed"],
                ["wrapped", "has a signature that does not cover its Body, so the Body is not what was signed"],
                ["wrapped_dup", "has a signed reference to 'Body-9' that cannot be read: xml.canonicalize: 2 elements have {http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-utility-1.0.xsd}Id=\"Body-9\", and a signed ID must be one element's (two is how a signature is wrapped round other content)"],
                ["expired", "expired at "],
                ["unsigned", "is not signed (its wsse:Security has no ds:Signature), and security's verify asks that it be"],
                ["othercert", "is signed with another certificate than the one security's verify pins"],
                ["encrypted", "is encrypted (xenc:EncryptedData), which is not read"],
                ["forged", "has a signature that does not verify with the certificate security's verify pins"],
                ["flipped", "has a signature that does not verify with the certificate security's verify pins"]]
    for each rf in refusals
        s = soap.service(wsdl, { endpoint: base + "/signed?case=" + rf[0], security: { verify: scert } })
        r = s.call("add", { a: 2, b: 40 })
        said("refused: " + rf[0], error, "soap: the answer from " + base + "/signed?case=" + rf[0] + " " + rf[1])
        error.clear()
    next
    s = soap.service(wsdl, { endpoint: base + "/raw?case=empty", security: { verify: scert } })
    r = s.call("add", { a: 2, b: 40 })
    said("an answer with no security header", error, "soap: the answer from " + base + "/raw?case=empty is not signed (it has no wsse:Security header), and security's verify asks that it be")
    error.clear()

    print "-- the option refused, before anything is sent"
    x = soap.client(base, { security: { usrname: "a" } })
    said("a field it has not", error, "soap: security has no field 'usrname' (its fields are: username, password, password_type, timestamp, sign, verify)")
    error.clear()
    x = soap.client(base, { security: { username: "a" } })
    said("a username without a password", error, "soap: security gives a username without a password")
    error.clear()
    x = soap.client(base, { security: { username: "a", password: "b", password_type: "plain" } })
    said("a password type", error, "soap: security's password_type is \"text\" or \"digest\", not plain")
    error.clear()
    x = soap.client(base, { security: { timestamp: 0 } })
    said("a timestamp of 0", error, "soap: security's timestamp is the whole seconds a message is good for, from 1")
    error.clear()
    x = soap.client(base, { security: { sign: { key: ckey, certificate: ccert, digest: "sha1" } } })
    said("signing with SHA-1", error, "soap: security's sign digest sha1 is refused: SHA-1 signatures are forgeable (sha256 or sha512)")
    error.clear()
    x = soap.client(base, { security: { sign: { key: okey, certificate: ccert } } })
    said("a key and a certificate that are not a pair", error, "soap: security's sign key and certificate do not belong together (the certificate is for another key)")
    error.clear()
    x = soap.client(base, { security: { sign: { key: ckey } } })
    said("a key with no certificate", error, "soap: security's sign needs both its key and its certificate")
    error.clear()
    x = soap.client(base, { security: { verify: "not a certificate" } })
    check("verify that is not a certificate", starts_with(error.message, "soap: security's verify is not an X.509 certificate (PEM text or DER): "), true)
    error.clear()
    on error stop

    print ""
    print "checks: " + string(g.checks)
    print "mismatches: " + string(g.bad)
end program

function nonce_of(sent)
    at = find(sent, "<wsse:Nonce")
    return mid(sent, at, 200)   ' past the EncodingType, into the nonce itself
end function

' the statement before raised (`e`) with these words (or, for "expired at ",
' words that start so: the time is the service's)
function said(what, e, words)
    g.checks = g.checks + 1
    if not e then
        g.bad = g.bad + 1
        print "MISMATCH " + what + ": nothing was raised"
        return nothing
    end if
    if e.message = words or (ends_with(words, "expired at ") and starts_with(e.message, words)) then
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
