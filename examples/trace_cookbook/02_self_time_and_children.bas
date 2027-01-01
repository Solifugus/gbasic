' Recipe 2 -- Self time when children overlap, or outlive their parent.
'
' self = duration less the UNION of the children's intervals, each CLIPPED
' to the parent's own. Two concurrent children do not count twice, a child
' that ran past its parent's end does not make self negative, and what was
' clipped off is reported (children_outside on the parent, outside_parent on
' the child) rather than folded in. An open child counts to the parent's end.
program main(args)
    load trace from "../../stdlib/trace.bas"

    root = trace.begin("batch", { at: 0 })
    a = trace.close(trace.open(root, "tool a", { at: 1 }), { at: 4 })
    b = trace.close(trace.open(root, "tool b", { at: 3 }), { at: 6 })   ' overlaps a
    c = trace.close(trace.open(root, "tool c", { at: 8 }), { at: 12 })  ' outlives the root
    d = trace.open(root, "tool d", { at: 9 })                           ' never closed
    root = trace.close(root, { at: 10 })

    x = trace.report([root, a, b, c, d])
    r = x.spans[0]
    print "root: duration " + r.duration + ", self " + r.self + " (children's union is 7: [1,6] and [8,10])"
    print "children's time past the root's end: " + r.children_outside
    print "open when the root ended: " + count(r.open_children) + " child"
    print "tool c's time outside its parent: " + x.spans[3].outside_parent
    print "tool d: ended " + x.spans[4].ended + ", duration " + string(x.spans[4].duration)
    print "report: " + x.unclosed + " unclosed of " + count(x.spans)
end program
