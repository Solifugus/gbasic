' §9d: no silent fallback, ever.
'
' A configured local authority that cannot be reached is a FAILURE, not a
' reason to open a local store. This program does nothing but try to start, so
' what the suite measures afterwards is unambiguous: the refusal's words, and
' whether a database file exists. A fallback leaves one; its absence is the
' evidence, and it is the only evidence a fallback could not have avoided
' leaving behind.
load identity as id

program main( args )
    auth = id.authority({ config: args[0] })
    print "STARTED " + id.capabilities(auth).transport
    ignored = id.release(auth)
end program
