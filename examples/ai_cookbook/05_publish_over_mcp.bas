' Recipe 5 -- The same toolset published over the Model Context Protocol.
'
' mcp.handle turns one JSON-RPC request into one response, in process: the
' stdio and HTTP transports both call it, so a toolset published to an
' outside client is the toolset the agent used, with its schema generated
' from the same declaration. initialize, tools/list and tools/call are shown
' here as the client would send them; mcp.serve_stdio(ts, opts) is the
' one-line server.
program main(args)
    load mcp from "../../stdlib/mcp.bas"
    load tools from "../../stdlib/tools.bas"

    function search_docs(a)
        return "policy.md line 1: travel over 500 dollars is approved by the department head"
    end function

    ts = tools.define("helpdesk", [
        { name: "search_docs", describe: "search the documents",
          params: [ { name: "q", type: "string", describe: "the question", required: true } ],
          reads: ["docs"], mutates: [], fn: search_docs } ])
    opts = { name: "helpdesk-mcp", version: "1.0.0" }

    function ask(ts, opts, req)
        return decode(mcp.handle(ts, opts, json_encode(req)))
    end function

    i = ask(ts, opts, { jsonrpc: "2.0", id: 1, method: "initialize", params: { protocolVersion: "2025-06-18" } })
    print "initialize -> protocol " + i.result.protocolVersion + ", server " + i.result.serverInfo.name
    l = ask(ts, opts, { jsonrpc: "2.0", id: 2, method: "tools/list" })
    print "tools/list -> " + l.result.tools[0].name + ": " + l.result.tools[0].description
    print "  input schema: " + encode(l.result.tools[0].inputSchema)
    c = ask(ts, opts, { jsonrpc: "2.0", id: 3, method: "tools/call", params: { name: "search_docs", arguments: { q: "travel" } } })
    print "tools/call -> " + c.result.content[0].text
    u = ask(ts, opts, { jsonrpc: "2.0", id: 4, method: "tools/call", params: { name: "nosuch", arguments: {} } })
    print "an unknown tool -> isError " + u.result.isError
end program
