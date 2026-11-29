' A parsed XML node takes the xml module's verbs as methods (2026-11-29,
' Matthew: the reference documented node.find/node.attr/node.text, and they
' raised on what is a plain record): `node.find(p)` is `xml.find(node, p)`.
' Each method beside its module form on the same node; nodes from every
' builder; receivers a variable, a field, an index, a call and a chain; a
' record built by hand with the same fields gets NO methods (nothing guessed
' from field names) and is still `=` to the node; and what is not a node
' afterwards (serialize, merge), said. The runner skips this fixture, saying
' so, on a build without xml.
' usage: gbasic node_methods.bas DIR
load xml

function check(what, got, want)
    if string(got) = string(want) and type(got) = type(want) then
        print "ok " + what
    else
        print "MISMATCH " + what + ": got " + type(got) + " " + string(got) + ", want " + type(want) + " " + string(want)
    end if
    return nothing
end function

function refusal(f, arg)
    on error goto next
    x = f(arg)
    if error then
        return error.message
    end if
    return "no refusal"
end function

function plain_attr(r)
    return r.attr("id")
end function

function plain_expr_attr(rs)
    return rs[0].attr("id")
end function

function missed_text(d)
    return d.find("nope").text()
end function

function missed_var_text(d)
    n = d.find("nope")
    return n.text()
end function

function after_serialize(d)
    back = deserialize(serialize(d))
    return back.attr("id")
end function

function after_merge(d)
    return merge(d, { extra: 1 }).attr("id")
end function

program main(args)
    dir = args[0]
    text = "<order id='A1' xmlns:p='urn:p'><item n='1'>Widget</item><item n='2'>Gadget</item><p:note>  spaced  </p:note><box><item n='3'>Inner</item></box></order>"
    doc = xml.parse(text)

    ' each method beside its module form
    check("find", doc.find("item"), xml.find(doc, "item"))
    check("find a path", doc.find("box/item"), xml.find(doc, "box/item"))
    check("find a miss is unknown", is_unknown(doc.find("nope")), true)
    check("find_all", doc.find_all("item"), xml.find_all(doc, "item"))
    check("find_all a miss is empty", len(doc.find_all("nope")), 0)
    check("attr", doc.attr("id"), xml.attr(doc, "id"))
    check("attr's default", doc.attr("missing", "dflt"), xml.attr(doc, "missing", "dflt"))
    check("attr absent is unknown", is_unknown(doc.attr("missing")), true)
    check("text", doc.find("item").text(), xml.text(xml.find(doc, "item")))
    check("text trims as xml.text does", doc.find("note").text(), "spaced")
    check("encode", doc.encode(), xml.encode(doc))
    check("encode pretty", doc.encode(true), xml.encode(doc, true))

    ' every receiver form
    first = doc.find("item")
    check("a variable", first.attr("n"), "1")
    check("a chain of calls", doc.find("box").find("item").text(), "Inner")
    check("an index of a call", doc.find_all("item")[1].text(), "Gadget")
    check("a child by index", doc.children[1].attr("n"), "2")
    holder = { node: doc }
    check("a field", holder.node.attr("id"), "A1")
    check("a field's chain", holder.node.find("item").text(), "Widget")
    check("in parentheses", (doc.find_all("item")[0]).text(), "Widget")
    for each it, i in doc.find_all("item")
        check("a loop variable " + string(i), it.attr("n"), string(i + 1))
    next

    ' every builder marks its nodes
    w = write({file}join_path(dir, "n.xml"), text)
    check("parse_file", xml.parse_file(join_path(dir, "n.xml")).attr("id"), "A1")
    check("parse with options", xml.parse(text, { keep_space: true, positions: true }).find("item").text(), "Widget")
    check("parse_html", xml.parse_html("<html><body><p class='x'>Hi</p></body></html>").find("body/p").attr("class"), "x")
    rd = xml.reader(join_path(dir, "n.xml"))
    found = rd.skip_to("box")
    check("a reader's subtree", rd.subtree().find("item").attr("n"), "3")
    c = rd.close()

    ' a node is still a record: its fields, its kind, its equality
    check("type", type(doc), "record")
    check("fields read as before", doc.attrs.id + " " + doc.name, "A1 order")
    e = xml.parse("<e k='v'/>")
    by_hand = { name: "e", qname: "e", ns: nothing, attrs: { k: "v" }, children: [] }
    check("= to a record built by hand", e = by_hand, true)
    check("json_encode the same", json_encode(e), json_encode(by_hand))
    copy = e
    copy.attrs.k = "w"
    check("a changed copy keeps its methods", copy.attr("k"), "w")
    check("and the node is unchanged", e.attr("k"), "v")

    ' only a parsed node: nothing is guessed from field names
    check("a record built by hand has no methods",
          refusal(plain_attr, by_hand), "undefined function: r.attr -- 'r' does not define 'attr'")
    check("nor one reached by index", refusal(plain_expr_attr, [by_hand]), "unknown method: attr")
    check("after serialize a node is a plain record",
          refusal(after_serialize, doc), "undefined function: back.attr -- 'back' does not define 'attr'")
    check("and after merge, as for a shape", refusal(after_merge, doc), "unknown method: attr")

    ' a missed find, said
    check("a method on a missed find", refusal(missed_text, doc),
          "the receiver is unknown, which has no methods, so .text() cannot be called on it: a find that matched nothing answers unknown; check it with is_unknown first")
    check("and through a variable", refusal(missed_var_text, doc),
          "n is unknown, which has no methods, so .text() cannot be called on it: a find that matched nothing answers unknown; check it with is_unknown first")
    print "done"
end program
