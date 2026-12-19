' The gBASIC site, static prototype -- the whole thing is one `server` block.
'
' This file used to be a hand-rolled `if req.path = "/"` chain over
' `webserver.listen` plus HTML built by string concatenation. It predates the
' declarative server block, and a site whose job is to show the platform off
' had stopped using it. Routing, static files and the drain hook are all
' declarations now; what is left is the copy.
'
' Run it from the repository root:
'
'   GBASIC_PATH=stdlib ./gbasic examples/gbasic_site/site.bas
'
' It prints the port and writes it to examples/gbasic_site/tmp_port.txt.
' Stop it with SIGTERM -- there is deliberately no shutdown route, since an
' unauthenticated remote kill switch is not something to ship as an example.
'
' The Postgres-backed site (site_postgres.bas) carries the forum, sessions and
' moderation; this one is the shape without a database.

function page(title, body)
    return ("<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">" +
            "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">" +
            "<title>" + title + "</title>" +
            "<link rel=\"stylesheet\" href=\"/static/site.css\"></head><body>" +
            body +
            "<script src=\"/static/site.js\"></script></body></html>")
end function

function nav()
    return ("<nav><a href=\"/\">Home</a><a href=\"/docs\">Docs</a>" +
            "<a href=\"/examples\">Examples</a><a href=\"/book\">Book</a>" +
            "<a href=\"/download\">Download</a>" +
            "<a href=\"/about\">About</a></nav>")
end function

function html(title, body)
    return { headers: { "content-type": "text/html; charset=utf-8" },
             body: page(title, body) }
end function

' ---------------------------------------------------------- the book
' The paperback prints two promises about this site: that the examples are
' downloadable from the page for the book, and that the same page carries
' the errata. A printed promise cannot be moved afterwards, so the page has
' to exist and stay reachable.

' THIS IS NOT THE RELEASE VERSION AND MUST NOT BE BUMPED WITH ONE. It is the
' release Volume 1 was WRITTEN AGAINST, whose archive checksum is printed in the
' paperback, where it cannot be corrected afterwards -- so it changes only when
' a new EDITION is pinned, which is not a release decision.
'
' IT WAS BUMPED WITH A RELEASE ONCE, which is why this comment exists: a8ef5e3
' (0.4.0, 2026-10-02) moved it 0.3.0 -> 0.4.0 alongside the real version, so
' this page said "Volume 1 - gBASIC 0.4.0" about a book written against 0.3.0.
' The live page was unaffected and went on correctly promising 0.3.0, so the
' public promise held and nothing failed -- the three version gates read
' `version: "..."` and cannot see this function. Found 2026-10-03 while checking
' whether the site was ready to deploy for 0.5.0, by noticing that the live page
' and this one disagreed. See RELEASING.md: bump the six by name, never by sweep.
function book_version()
    return "0.3.0"
end function

function book_errata()
    return []
end function

function book_errata_html()
    items = book_errata()
    if count(items) = 0 then
        return ("<p>None reported yet. That is not a claim that there are " +
                "none &mdash; it is a claim that nobody has told us. If you " +
                "find something, the note below says how.</p>")
    end if
    out = "<dl class=\"errata\">"
    for each item in items
        out = (out + "<dt>" + item.where + "</dt><dd>" + item.says +
               " <strong>" + item.truth + "</strong> " +
               "<span class=\"when\">(" + item.found + ")</span></dd>")
    next item
    return out + "</dl>"
end function

server site( port: 0 )

    get "/"( req )
        body = ("<main class=\"shell\"><section class=\"hero\">" +
                "<p class=\"eyebrow\">gBASIC — Good BASIC — " + G.version + "</p>" +
                "<h1>A modern BASIC for business programming.</h1>" +
                "<p class=\"motto\">A future, built on the lessons of the past.</p>" +
                "<p>Familiar control flow, plus records, first-class functions, " +
                "watchers, shared-nothing actors, and typed values for dates, " +
                "durations and money. Around it sits a working platform: databases, " +
                "a hardened web server, spreadsheets, statistics, charts, a native " +
                "GUI and an AI stack.</p>" +
                "<p>This page is served by a gBASIC program that is one " +
                "<code>server</code> declaration long.</p>" +
                nav() + "</section></main>")
        return html("gBASIC", body)
    end get

    get "/docs"( req )
        body = ("<main class=\"shell\"><h1>Docs</h1>" +
                "<p>The tutorial teaches the language; the reference is the " +
                "complete surface; fifteen cookbooks work through real tasks. " +
                "Every code block and every output block on a cookbook page is " +
                "owned by a file the test suite runs and compares byte for byte, " +
                "so a page cannot drift from the product without a test going " +
                "red.</p>" +
                "<div class=\"stack\">" +
                "<div class=\"list-item\"><h2>Money and business</h2>" +
                "<p>Exact currency across 178 currencies, time value of money, " +
                "double-entry accounting, loan servicing, deposits, credit " +
                "analytics.</p></div>" +
                "<div class=\"list-item\"><h2>Data</h2>" +
                "<p>Spreadsheets read, edited and recalculated in place; " +
                "databases over ODBC, PostgreSQL and SQLite; charts as " +
                "deterministic SVG; what a database estate says about itself.</p>" +
                "</div>" +
                "<div class=\"list-item\"><h2>Applications</h2>" +
                "<p>A declarative web server, native GTK 4 windows, statistics, " +
                "securities analysis, and an AI stack that keeps a conversation " +
                "in a value you can store.</p></div>" +
                "</div>" + nav() + "</main>")
        return html("gBASIC Docs", body)
    end get

    get "/examples"( req )
        body = ("<main class=\"shell\"><h1>Examples</h1>" +
                "<p>The repository carries working programs for files, arrays, " +
                "SQLite, PostgreSQL, web clients, web servers, spreadsheets, " +
                "charts and native windows. This site is one of them.</p>" +
                "<p>They are not illustrations: the same programs are run by the " +
                "test suite on every change, so an example that stopped working " +
                "fails the build.</p>" +
                nav() + "</main>")
        return html("gBASIC Examples", body)
    end get

    get "/about"( req )
        body = ("<main class=\"shell\"><h1>About gBASIC</h1>" +
                "<p>gBASIC takes what BASIC got right -- a program you can read " +
                "aloud -- and grows modern features where they pay for " +
                "themselves. It is implemented as a tree-walking interpreter in " +
                "C11 and ships as a single binary.</p>" +
                "<p>Version " + G.version + " is an early release and the number " +
                "is honest about that. It is not a sketch: " + G.suites +
                " test suites gate every change and the goldens are byte-exact. " +
                "Platform is Linux; macOS and Windows are not tested and no " +
                "support for them is claimed.</p>" +
                nav() + "</main>")
        return html("About gBASIC", body)
    end get

    ' THE DOWNLOAD. Its own route rather than a page of prose, because what a
    ' reader needs here is a link, a checksum and the honest limits -- and every
    ' figure on it is MEASURED (tools/build-release-tarball.sh asserts the glibc
    ' floor; the library count was counted by loading all 62).
    get "/download"( req )
        body = ("<main class=\"shell\"><section class=\"hero\">" +
                "<p class=\"eyebrow\">gBASIC — Good BASIC — " + G.version + "</p>" +
                "<h1>Download</h1>" +
                "<p>Linux, x86-64. Extract it anywhere and run it &mdash; " +
                "there is no install step and nothing to set.</p>" +
                "<pre><code>tar xzf gbasic-" + G.version + "-linux-x86_64.tar.gz\n" +
                "gbasic-" + G.version + "-linux-x86_64/bin/gbasic</code></pre>" +
                "<p><a href=\"/download/gbasic-" + G.version + "-linux-x86_64.tar.gz\">" +
                "gbasic-" + G.version + "-linux-x86_64.tar.gz</a> " +
                "(<a href=\"/download/gbasic-" + G.version +
                "-linux-x86_64.tar.gz.sha256\">sha256</a>)</p>" +
                "<h2>Or the one that talks to things</h2>" +
                "<p>The download above needs nothing at all, which is why it " +
                "is the one to take first. It also cannot open a database or " +
                "fetch a URL. If you want those, take this one instead &mdash; " +
                "same language, same libraries, and SQLite, HTTP, the web " +
                "client, email and the crypto builtins all working.</p>" +
                "<p><a href=\"/download/gbasic-" + G.version + "-linux-x86_64-full.tar.gz\">" +
                "gbasic-" + G.version + "-linux-x86_64-full.tar.gz</a> " +
                "(<a href=\"/download/gbasic-" + G.version +
                "-linux-x86_64-full.tar.gz.sha256\">sha256</a>)</p>" +
                "<p>It expects SQLite, libcurl, OpenSSL and zlib to be on the " +
                "machine &mdash; present by default on ordinary desktop and " +
                "server installs, and the sonames are the same across every " +
                "distribution listed below, which is measured rather than " +
                "assumed. If one is missing the binary will not start, so if " +
                "you are on something minimal, take the first download.</p>" +
                "<p>Spreadsheets (<code>xlsx</code>), XML and " +
                "<code>password_hash</code> are deliberately not in either " +
                "one: libxml2 and libxcrypt are the two libraries whose " +
                "soname is spelled differently on different distributions, so " +
                "a download linking them would fail to start somewhere. Those " +
                "need a build from source, which is a <code>make</code> " +
                "away.</p>" +
                "<h2>What it runs on</h2>" +
                "<p>Built against glibc 2.34, so it covers RHEL, Rocky and Alma 9, " +
                "Ubuntu 22.04 LTS and later, Debian 12 and later, and anything " +
                "newer. It is built in a container on the oldest supported " +
                "toolchain for that reason, and the build refuses to publish an " +
                "artifact whose floor has risen.</p>" +
                "<h2>What is in both</h2>" +
                "<p>The language, and every standard library that is pure " +
                "gBASIC &mdash; dates, money, finance, accounting, lending, " +
                "statistics, charts, frames and the rest need nothing but the " +
                "interpreter, so they work in either download.</p>" +
                "<p>The libraries that talk to something outside the process " +
                "are the difference between the two. PostgreSQL, ODBC, LDAP " +
                "and the GTK desktop libraries are in neither: they are the " +
                "ones whose versions really do differ from one distribution " +
                "to the next, which is what a download cannot paper over. " +
                "Build from source for those; it is a <code>make</code> " +
                "away.</p>" +
                nav() + "</section></main>")
        return html("Download gBASIC", body)
    end get

    get "/book"( req )
        v = book_version()
        body = ("<main class=\"shell\"><section class=\"hero\">" +
                "<p class=\"eyebrow\">Volume 1 &middot; gBASIC " + v + "</p>" +
                "<h1>Learning Programming</h1>" +
                "<p>Programming from nothing, at a prompt, building one " +
                "program until it is something you would show somebody. " +
                "No experience assumed.</p>" +
                "<p>Paperback, ISBN 9798177530765.</p>" +

                "<h2>The examples</h2>" +
                "<p>Every program printed in the book, and every transcript " +
                "the book quotes. The transcripts are the useful part when " +
                "something goes wrong: if a chapter's output does not match " +
                "what you got, the file beside the program is what it " +
                "printed on the machine that wrote the book, so you have " +
                "something that works to compare against something that " +
                "does not.</p>" +
                "<p><a href=\"/download/" +
                "gbasic-learning-programming-examples.tar.gz\">" +
                "gbasic-learning-programming-examples.tar.gz</a> " +
                "(<a href=\"/download/" +
                "gbasic-learning-programming-examples.tar.gz.sha256\">" +
                "sha256</a>) &mdash; MIT licensed.</p>" +

                "<h2>The gBASIC this book was written against</h2>" +
                "<p>Every transcript in the book came back from <strong>" +
                "gBASIC " + v + "</strong>, so that release stays on this " +
                "site for as long as the edition is in print, and its " +
                "checksum is printed on page 9. Take a later version if one " +
                "is offered &mdash; the book says so &mdash; and if " +
                "something prints differently, this page is where the " +
                "difference is recorded.</p>" +

                "<h2>Errata</h2>" +
                book_errata_html() +
                "<p>If you find something the book got wrong and it is not " +
                "listed, please say so. Being told is the only way the list " +
                "gets made, and a reader who is stuck because a page is " +
                "wrong has no way of knowing it is the page.</p>" +

                nav() + "</section></main>")
        return html("Learning Programming &mdash; gBASIC", body)
    end get

    get "/health"( req )
        return { headers: { "content-type": "text/plain; charset=utf-8" }, body: "ok" }
    end get

    ' Static assets keep the /static/ prefix the deployment's nginx config
    ' serves directly, so the two agree about the URL shape. `web.static`
    ' canonicalizes and then checks containment, so a path climbing out of the
    ' root is refused rather than served.
    get "/static/{path...}"( req )
        return web.static(req.params.path, "examples/gbasic_site/static")
    end get

    on drain
        print "gbasic_site draining"
    end on

end server

program main( args )
    G = { version: "1.0.0-rc1", suites: "290" }

    port_file{file}= "examples/gbasic_site/tmp_port.txt"
    if exists(port_file) then delete(port_file)

    h = web.serve(web.configure(site, { port: configured_port() }))
    write(port_file, string(h.port))
    print "gbasic_site listening on 127.0.0.1:" + string(h.port)
end program

' The port comes from the environment or a file, so it is known only at run
' time -- which is exactly what `web.configure` is for: the head keeps its
' literals and the deployment still chooses the port.
function configured_port()
    env_port = env("GBASIC_SITE_PORT")
    if not is_unknown(env_port) then
        return port_from(trim(env_port), "GBASIC_SITE_PORT")
    end if
    config_file{file}= "examples/gbasic_site/server_port.txt"
    if not exists(config_file) then
        return 0
    end if
    return port_from(trim(read(config_file)), "server_port.txt")
end function

function port_from(text, source)
    if text = "" then
        return 0
    end if
    n = number(text)
    if is_unknown(n) or n != floor(n) or n < 0 or n > 65535 then
        error source + " must contain a port between 0 and 65535"
    end if
    return n
end function
