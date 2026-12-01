#!/usr/bin/env python3
"""ZEEP'S READING of a WSDL, in the form soap.describe writes (tests/run_soap.sh
tier wsdl): each operation of the one port asked for, its action, and its
input and output as zeep built them -- every element's namespace and name,
its type (a built-in's own name, a simple type's built-in base and its
enumeration), its occurrences and nillable, nesting indented, a type met
again on its own path written as "again". Never our reading: this is the
oracle soap.service's is held to.
usage: wsdl_oracle.py WSDL [PORT_NAME]"""
import sys
import zeep
from zeep.xsd import ComplexType, Element, Any
from zeep.xsd.types.builtins import BuiltinType
from zeep.xsd.types.simple import AnySimpleType
from zeep.xsd.types.any import AnyType
from zeep.xsd.types.collection import ListType
from zeep.xsd.elements.indicators import Choice, Sequence, All, Group

XS = "http://www.w3.org/2001/XMLSchema"

def key(q):
    return "{%s}%s" % (q.namespace or "", q.localname)

def simple_text(t):
    # a built-in's own name; a restriction's built-in base and its values;
    # a list type's items
    if isinstance(t, ListType):
        return " list of" + simple_text(t.item_type)
    enum = []
    seen = 0
    while t is not None and seen < 20:
        seen += 1
        if t.qname is not None and t.qname.namespace == XS:
            out = " " + t.qname.localname
            return out + (" (" + "|".join(enum) + ")" if enum else "")
        facets = getattr(t, "_restriction", None)
        if not enum and getattr(t, "enumeration", None):
            enum = list(t.enumeration)
        base = getattr(t, "base_class", None)
        nxt = None
        for b in type(t).__mro__[1:]:
            q = getattr(b, "_default_qname", None)
            if q is not None and q.namespace == XS:
                nxt = b
                break
        if nxt is not None:
            return " " + nxt._default_qname.localname + (" (" + "|".join(enum) + ")" if enum else "")
        return " ?" + repr(t)
    return " ?"

def type_text(t):
    if isinstance(t, AnyType) and t.qname is not None and t.qname.localname == "anyType":
        return " anyType"
    if isinstance(t, ComplexType):
        # simpleContent: zeep holds the value as an element `_value_1`, and
        # it is written as the value's type
        if isinstance(t._element, Element) and t._element.name == "_value_1":
            return simple_text(t._element.type)
        return ""
    return simple_text(t)

def occurs(min_o, max_o):
    mx = "unbounded" if max_o == "unbounded" else str(max_o)
    return " [%s..%s]" % (min_o, mx)

def flat(indicator, optional=False, repeated=False):
    """the elements of a content model, as soap.bas flattens it: a choice's
    and an optional group's children optional, a repeated group's repeated"""
    out = []
    for name, el in indicator.elements_nested if hasattr(indicator, "elements_nested") else []:
        if isinstance(el, (Choice, Sequence, All, Group)):
            g_opt = optional or el.min_occurs == 0 or isinstance(el, Choice)
            g_rep = repeated or el.max_occurs != 1
            inner = el.child if isinstance(el, Group) else el
            out.extend(flat(inner, g_opt, g_rep))
        else:
            out.append((el, optional, repeated))
    return out

def describe_type(t, pad, lines, path):
    if not isinstance(t, ComplexType):
        return
    k = key(t.qname) if t.qname is not None else id(t)
    if k in path:
        lines.append(pad + "(%s again, as above)" % k)
        return
    path = path + [k]
    for el, opt, rep in flat(t._element) if t._element is not None else []:
        mn = 0 if opt else el.min_occurs
        mx = "unbounded" if rep else el.max_occurs
        if isinstance(el, Any):
            lines.append(pad + "any" + occurs(mn, mx))
            continue
        line = pad + key(el.qname) + " :" + type_text(el.type) + occurs(mn, mx)
        if el.nillable:
            line += " nillable"
        lines.append(line)
        describe_type(el.type, pad + "  ", lines, path)
    for a in t.attributes:
        name, attr = a
        lines.append(pad + "@" + key(attr.qname) + " :" + simple_text(attr.type) + (" required" if attr.required else ""))

def main():
    wsdl = sys.argv[1]
    want_port = sys.argv[2] if len(sys.argv) > 2 else None
    c = zeep.Client(wsdl)
    lines = []
    for svc in c.wsdl.services.values():
        for pname, port in svc.ports.items():
            if want_port and pname != want_port:
                continue
            for oname, op in port.binding._operations.items():
                lines.append('operation %s action="%s"' % (oname, op.soapaction or ""))
                for which in ("input", "output"):
                    lines.append("  " + which)
                    body = getattr(op, which).body
                    if body is None:
                        continue
                    el = body
                    line = "    element " + key(el.qname) + " :" + type_text(el.type)
                    if el.nillable:
                        line += " nillable"
                    lines.append(line)
                    describe_type(el.type, "      ", lines, [])
            print("\n".join(lines))
            return
    sys.exit("no such port")

main()
