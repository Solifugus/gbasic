' source_sections of a file, as JSON: run_source_sections.sh compares it
' with the answer Studio's own derivation gave (NAME.expected.json).
program main( args )
    print json_encode(source_sections(read(args[0])))
end program
