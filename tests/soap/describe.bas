' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' soap.describe of a WSDL (args[0], a URL or a file; args[1] a port's name,
' or "-"), for tests/run_soap.sh's wsdl tier, which holds it to zeep's
' reading of the same WSDL (tests/soap/wsdl_oracle.py).
load soap

program main(args)
    o = { endpoint: "http://127.0.0.1:1/unused" }
    if count(args) > 1 and args[1] != "-" then
        o.port = args[1]
    end if
    w = args[0]
    if not starts_with(w, "http") then
        w = {file}w
    end if
    print soap.describe(soap.service(w, o))
end program
