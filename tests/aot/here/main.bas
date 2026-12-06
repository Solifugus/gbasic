' here(): the directory of the file a call is written in (tests/run_aot.sh,
' tier here). Run interpreted and built, from another working directory; the
' built copy runs again once lib/ and its data are gone.
load stamps from "lib/stamps.bas"
load relay from "relay/relay.bas"

function root_dir()
    return here()
end function

program main(args)
    print "the program's own: " + file_name(here()) + " " + file_name(root_dir())
    print "the library's: " + file_name(stamps.dir())
    print "its data: " + stamps.greeting()
    print "deeper data: " + stamps.deeper()
    ' the library's function handed to another library and called there
    print "a callback: " + file_name(relay.call(stamps.dir))
    ' the root's function called there is still the root's
    print "the root's, called back: " + file_name(relay.call(root_dir))
    ' a method the library declares when its function runs
    r = stamps.maker()
    print "a method it declared: " + file_name(r.where())
end program
