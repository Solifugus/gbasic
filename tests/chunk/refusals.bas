' Every refusal, each beside the working neighbour it differs from by one
' thing, so a refusal for the wrong reason, or for a right reason in the
' wrong words, is a diff.
program main()
    load chunk
    function said(f, a, b)
        on error goto next
        r = f(a, b)
        if error then
            return error.message
        end if
        return "ok " + count(r)
    end function
    function said1(f, a)
        on error goto next
        r = f(a)
        if error then
            return error.message
        end if
        return "ok " + string(r)
    end function
    print said(chunk.text, "x", nothing)
    print said(chunk.text, 5, nothing)
    print said(chunk.text, "x", 5)
    print said(chunk.text, "x", { size: 3 })
    print said(chunk.text, "x", { sizes: 3 })
    print said(chunk.text, "x", { size: 0 })
    print said(chunk.text, "x", { size: 2.5 })
    print said(chunk.text, "x", { size: "9" })
    print said(chunk.text, "x", { size: 10, overlap: 9 })
    print said(chunk.text, "x", { size: 10, overlap: 10 })
    print said(chunk.text, "x", { size: 10, overlap: -1 })
    print said(chunk.text, "x", { overlap: 3 })
    print said(chunk.text, "x", { tokens: 100, chars_per_token: 4 })
    print said(chunk.text, "x", { tokens: 100 })
    print said(chunk.text, "x", { tokens: 100, chars_per_token: 0 })
    print said(chunk.text, "x", { tokens: 0, chars_per_token: 4 })
    print said(chunk.text, "x", { size: 10, tokens: 3, chars_per_token: 4 })
    print said(chunk.text, "x", { chars_per_token: 4 })
    print said(chunk.text, "x", { tokens: 1, chars_per_token: 0.5 })
    print said(chunk.by_size, "x", { size: 4 })
    print said(chunk.by_size, "x", nothing)
    print said(chunk.pages, ["x"], nothing)
    print said(chunk.pages, "x", nothing)
    print said(chunk.pages, [5], nothing)
    print said(chunk.pages, [{ n: 1 }], nothing)
    print said(chunk.pages, [{ n: 1, text: "x" }], nothing)
    print said(chunk.pages, ["x"], { page: 3 })
    print said1(chunk.calibrate, [{ text: "abcd", tokens: 2 }])
    print said1(chunk.calibrate, [])
    print said1(chunk.calibrate, "x")
    print said1(chunk.calibrate, [{ text: "abc", tokens: 0 }])
    print said1(chunk.calibrate, [{ text: "abc" }])
    print said1(chunk.calibrate, [{ text: "abc", tokens: "2" }])
    print said1(chunk.context, chunk.text("x")[0])
    print said1(chunk.context, {})
    print said1(chunk.describe, chunk.text("x")[0])
    print said1(chunk.describe, 1)
    print said1(chunk.units, "x")
    print said1(chunk.units, nothing)
end program
