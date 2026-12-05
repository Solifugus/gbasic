' `show:` and `edit:` are not a part's options (§5.2 question 22): a part is
' bound by its form or table.
window w( title: "x" )
    column
        field a( label: "A", show: acct.balance )
        field b( label: "B", edit: true )
    end column
end window
print "never runs"
