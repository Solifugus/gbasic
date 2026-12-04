# OpenAPI, Swagger UI and the G-SQL console on a `server` block

Status: **Proposal, 2026-11-29; questions 1-8 ruled the same day (§6), and
error messages, branding and error pages agreed (§7). Increment 1 BUILT
2026-12-01: handlers and the document (§8), statuses and error pages (§9).
Increment 2 BUILT the same day: Swagger UI (§10), and `auth:` (§11).** It records what Matthew asked for, the proposal, his
rulings, and what was built. The G-SQL shell (`gbasic --gsql`, built the
same day) and the SOAP client (a separate increment) are not covered here.

## 1. What was asked

> gBASIC needs the option to provide a swagger and we also need a G-SQL
> interface for run-time maintenance. What if we provide options for one, the
> other, or both via the same page. This would use the same auth as the REST
> API with additional measures for the G-SQL? Separately, we provide a CLI
> interface using local user (same user as app) for auth.

His answers on 2026-11-29: **bundle the real Swagger UI** (familiar to anyone
outside the organization who is handed the API); **the console may share the
API's port**, as an option, since in some places only web ports are reachable
(remote administration; an SSH tunnel is the better route where there is
one); **an IP allowlist with wildcards, default 127.0.0.1**; **read-only by
default**; he asked to see how a write would play out (§4.3).

## 2. What there is today

- A `server` block declares its routes as data (docs/plat-web-design-draft.md,
  docs/web_routing.md), each handler `get "/path"( req )` returning a
  response record. Nothing in a handler says what its body or answer is.
- Auth is the handler's own: `with principal`, `crypto` (JWT, CSRF, signed
  cookies), `otp`, client certificates (`client_ca`, `require_client_cert`),
  `web.trust_proxy`. Per-route auth declarations were listed as a non-goal of
  the first web design.
- Shapes give a JSON Schema (`json_schema(shape)`), held by run_shapes' schema
  tier to what the lock converts: what the schema admits, the lock converts.
- G-SQL's owner is reached through a socket in the database's 0700 directory.

## 3. OpenAPI: the handler header is the specification

### 3.1 The proposal

A handler takes shape locks as a function does, so one declaration both
**checks** and **documents**:

```
shape invoice_in
    customer:number
    lines:array
    due:date
end shape

shape invoice
    id:number
    customer:number
    total:money(USD)
    status:text = "open"
end shape

server billing( port: 8443, tls: { cert: "c.pem", key: "k.pem" },
                openapi: { title: "Billing API", version: "1.4.0", ui: "/docs" } )

    ' Create an invoice.
    post "/invoices"( req, body:invoice_in ):invoice
        return create_invoice(body)
    end post

    ' One invoice by its number.
    get "/invoices/{id}"( req, id:number ):invoice
        return find_invoice(id)
    end get
end server
```

- **Checked.** The request body is converted into `invoice_in` before the
  handler runs; one that does not convert is a 400 naming the field
  (`{"problem": "due: '2026-13-01' is not a date"}`), and the handler never
  sees it. `{id}` arrives a number; `/invoices/abc` is a 400. What the
  handler returns converts into `invoice`, a failure being a 500 with the
  reason on stderr (as run_web_handler_errors holds today).
- **Documented.** `GET /openapi.json` is generated from the same headers:
  paths, path parameters, the request and response schemas (each shape once,
  in `components.schemas`, from `json_schema`), the 400, and the comment above
  a handler as its `summary`.
- **The specification cannot lie**, because it is not a second description.
  A test holds it so: random bodies generated from the published schema are
  accepted by the server, and random violations of it refused (the schema
  oracle of run_shapes, pointed at a live server).
- `ui:` serves the bundled Swagger UI at that path, pointed at the document.

### 3.2 Swagger UI, bundled

`swagger-ui-dist` (Apache-2.0, about 1.5 MB), one pinned release under
`stdlib/web/swagger-ui/` with its LICENSE, listed in LICENSING.md, its
sha256 recorded and checked by a suite, served read-only from memory with
long cache headers. No CDN: an API inside an organization often cannot reach
one, and a page that loads code from outside is a page someone has to audit.

### 3.3 Questions (Matthew's)

1. **Grammar, before 1.0.** A lock in a handler header is a syntax error
   today; allowing it is new grammar (the lock syntax a programmer already
   knows from functions, nothing else). Before 1.0, or a contextual form
   after (docs/shapes_design.md §9's rule)?
2. **Query parameters.** `( req, limit:number = 50 )` needs literal defaults
   on handlers, refused today; or query parameters stay in `req.query`,
   undocumented. (proposed: allow literal defaults here, as functions have)
3. **Other answers.** A 404 or 409 a handler returns: declared in the header
   options (`responses: { 404: problem }`), or the document lists only what
   the header says (200 and 400). (proposed: the option)
4. **Auth in the document.** `securitySchemes` needs to know how the server
   authenticates, which nothing declares today (§2). A server option naming
   the scheme (`auth: "bearer"`, `"cookie"`, `"client_cert"`) that both the
   document and the console (§4) read, or leave it out of the document?

## 4. The G-SQL console

### 4.1 Reach: the allowlist narrows, it does not authenticate

```
server billing( port: 443, tls: {...},
                console: { database: "billing", path: "/admin/gsql",
                           allow: ["127.0.0.1", "::1", "10.20.0.0/16", "203.0.113.7"],
                           writes: ["dba"], second_factor: "totp" } )
```

- **Off unless declared.** `allow` defaults to `["127.0.0.1", "::1"]`.
- **The same port** is allowed (Matthew), and so is a listener of its own.
  Off loopback the console **refuses to start without TLS**.
- `10.20.*` is accepted as `10.20.0.0/16` and messages show the CIDR form;
  `*` and `0.0.0.0/0` are refused by name.
- **Behind a reverse proxy** every request comes from the proxy, so the
  allowlist reads the client address from `web.trust_proxy`'s chain, and only
  when trusted proxies are declared; otherwise it would admit everyone the
  proxy forwards. A test holds exactly that case.
- An address on the list still has to **sign in**: the API's own login, plus
  a second factor (`otp`'s TOTP, or a client certificate), a session bound to
  the address it was made from, a short idle timeout, CSRF and a rate limit.

### 4.2 Read-only unless granted

A principal not in `writes` reads. A write runs only after a preview and a
confirmation; DDL (`create`, `alter`, `drop`) needs a grant of its own.
Every statement, reads included, is written to an audit log with the
principal and address:

```
2026-11-29 14:02:11Z dba 10.20.4.17 COMMIT "update invoice set ..." rows=3 preview=a91f
```

### 4.3 A write, as it plays out

```
dba> update invoice set status = 'void' where customer = 88 and status = 'open'

  PREVIEW -- nothing is changed yet; 3 rows would change
  id    status  ->  status
  1042  open        void
  1043  open        void
  1051  open        void
  [Confirm 3 rows]  [Cancel]          preview a91f, valid 120 s
```

- **The preview** runs the statement in a transaction, reads the rows it
  touches before and after (their keys from the WHERE, their new values by
  RETURNING), then **rolls back**. No write transaction is held across
  requests: G-SQL has one writer, and holding it while a person decides would
  stop every other writer.
- **Confirm** runs it again in a new transaction and commits **only if it
  touches the same rows** (the same keys, from the same values); otherwise
  it refuses, "the rows changed since the preview; preview again".
- An `insert` previews the new rows with their defaults and serials; a
  `delete` previews the rows that would go.
- `update` or `delete` with no `where` is refused unless the row count is
  typed to confirm it.

### 4.4 Questions (Matthew's)

5. The console's login: the API's own (the program names a function that
   answers a principal for a request), or a separate account list of its own?
6. TOTP for the second factor by default, or a client certificate?
7. Where the audit log goes: a G-SQL table of the database itself (readable
   in the console, but an administrator with DDL could drop it), a file, or
   both?
8. One page for both halves (§1): the console's path and Swagger UI's under
   one `/admin` page with a link each, or each at its own path?

## 5. Increments (once ruled)

1. The OpenAPI document from handler headers (needs question 1), with the
   generated-bodies test.
2. Swagger UI bundled and served.
3. The console read-only: allowlist, login, second factor, audit log.
4. Writes: preview and confirm, grants, DDL.

## 6. Rulings (Matthew, 2026-11-29)

1. **Locks in handler headers: before 1.0.**
2. **Literal defaults on handler parameters: yes**; a parameter not in the
   path comes from the query string, converted by its lock, and is in the
   document as an optional query parameter. Functions already take a lock
   with a default (`function f(a, limit:number = 50)`, `f(1, "7")` converting),
   so a handler follows the function's rule.
3. **One error shape for the server, a short list of statuses per route**:
   `errors: problem` on the server is every error body's shape; a route names
   the statuses it can answer beyond 200 and 400 (spelling to settle: a header
   option, so no grammar beyond question 1's).
4. **`auth: { scheme, check }`, enforced**: `check(req)` answers a principal
   or unknown (401); the handler runs `with principal(p)`; every route is
   protected unless it says `public: true`. One declaration documents,
   enforces, and is the console's login.
5. **The console uses the API's login**, plus `writes:` grants and the second
   factor.
6. **TOTP by default**, `second_factor: "client_cert"` as the option;
   enrolment only over loopback or the CLI.
7. **The audit log is an append-only file**, shown read-only in the console.
8. **One `/admin` page linking what is enabled**, each at its own path; the
   API documentation may be public, the console never; the page lists only
   what its viewer may reach. Matthew's first idea of the console on the same
   page as the API documentation is dropped.

## 7. Error messages, branding and error pages (agreed 2026-11-29)

### 7.1 One error body: RFC 9457

Every error is a Problem Details body (`application/problem+json`): `type`
(`about:blank`), `title` (the status's own name), `status`, `detail` (a gBASIC
sentence, written by the same code that words a lock's refusal, so a bad body
reads as the same mistake in a program does), and two extensions, `field` and
`code`, the last from a closed list (`INVALID_FIELD`, `MISSING_FIELD`,
`UNKNOWN_FIELD`, `NOT_FOUND`, `UNAUTHORIZED`, `FORBIDDEN`, `CONFLICT`,
`INTERNAL`): a client tests `code`, a person reads `detail`, and rewording a
sentence breaks no client. It is §6 question 3's `errors:` default. A 500
never shows internals: its detail carries a reference, and the reason goes to
stderr and the log under it. `web.problem(404, "no invoice 1042")` makes a
handler's own the same way. Held by `jsonschema` against the RFC's schema and
the code list.

### 7.2 Branding, and Swagger looking like Swagger

`branding: { title, logo, accent }` is read by the `/admin` page, Swagger UI
(its title, logo and custom CSS hooks only; its layout untouched, so every
outside developer knows it) and the console. Our own pages share one small
stylesheet: system fonts, no outside assets, light or dark as the browser
says. The console looks unlike the documentation on purpose (a coloured bar,
the database's name always shown; `console: { label: "PRODUCTION" }`). A site
wanting another renderer serves `/openapi.json` to it.

### 7.3 Error pages

The same error, two forms by the request's `Accept`: a browser (`text/html`)
gets a page, a program the §7.1 body; the status and message are the same.

1. **Built in**, with nothing declared: a page in the `branding:` (logo,
   title, accent), the status in words, the detail, a way home, a 500's
   reference; inline and self-contained, so it cannot fail for want of a
   stylesheet.
2. **A designer's files**: `error_pages: { 404: "errors/404.html", 500: ...,
   default: ... }`, plain HTML with slots `{{status}}` `{{title}}`
   `{{detail}}` `{{reference}}` `{{path}}`, every slot HTML-escaped (a detail
   can quote what the visitor typed).
3. **In code**: `error_page: fn`, `fn(req, problem)` answering the page, so an
   error page is drawn by the site's own helpers like any other.

Rules: every error goes through it, those the server answers before any
handler too (no route, 405, 413, 408, 504, a malformed request, a handler that
failed); the real status is kept (a 404 page is a 404, never a 200); a page
that cannot be drawn (a missing file, a raising `error_page`) falls back to
the built-in one and is logged, and a missing file is refused when the server
starts; a 500 page shows its reference only. Tests: each error through each
level in both forms, a planted `<script>` in a path coming back escaped, a
raising `error_page` falling back, a missing file refused at start. Built with
§5's increment 1.

## 8. Built: increment 1, handlers and the document (2026-12-01)

Steps A and B of increment 1; `tests/run_web_openapi.sh` holds both.

**A. Handlers written with locks.** The grammar's one addition is a handler's
return type, `):invoice` (zero conflicts; a parameter's lock already parsed and
was refused by the evaluator). Settled while building, each the smallest
reading of §3.1 and §6:

- **`body` is the name.** A parameter the path captures comes from the path,
  one named `body` from the JSON body (post, put, patch, delete), any other
  from the query string. A capture with no parameter stays on `req.params`,
  so a handler `(req)` is untouched.
- **The checks are the interpreter's.** `_web.call` (src/modules/web_native.c)
  gathers each argument and converts it with the same `lock_convert` a
  function's argument goes through, its refusal in the lock's own words
  without the lock's line (a client never saw the program). Defaults may stand
  anywhere among a handler's parameters, since the server fills each by name.
- **A body is held to its published schema exactly**, not only to the lock:
  JSON type first, then the lock, then the pattern `json_schema` publishes
  (the same PCRE2). The lock alone is wider than the schema in measured
  places -- `"12"` for a number, `"1e3"`, `".5"` and `"12."` for money, a
  datetime without an offset, durations out of order -- and the ruling that
  the specification cannot lie means the server refuses what the document
  refuses. Order matters for the words: a month of 13 is refused by the lock
  ("a month is 1 to 12"), which says more than "not written as".
  **Except an unknown field (2026-12-03, docs/compatibility_1_0.md §5.2
  question 8):** it is dropped and said (2126 at the handler, the route
  named), not refused, and a request's shapes are published with
  `additionalProperties: true`, so the document still says what the server
  does. Refusing it meant a client one field newer broke every older server.
- **A handler's own error is raised**: `error web.problem(404, "...")`,
  since a returned problem could not convert into `:invoice`. Any other raise
  is re-raised and stays let-it-crash (plat-web §7b; run_web_handler_errors'
  crash_pool), so §7.3's "a handler that failed" is read as a refused or
  unconverted answer, not a raise. To be ruled if Matthew meant raises too.
- **An answer is written as its schema says** (`_web.encode`): a field left
  out gets its default, one that is nothing and not required is left out
  rather than written null, one that is required is a 500.

**B. The document.** `web.openapi(sv)` writes OpenAPI 3.1 from `_web.describe`
(each parameter's, body's and answer's schema from `lock_json_schema`, split
out of `json_schema`) and the comment run above each handler
(`source_comments` of its file). `openapi: { title, version, description,
path }` is a head option, the first that is a record (its words checked at
load time; web.configure's table agrees). Only the default site's routes are
documented. A route answering an untyped response record has a 200 with no
schema; 404 and other statuses a handler raises are not yet listed (§6 ruling
3's per-route statuses).

**Perturbations.** Step A: eleven planted, eight caught at first; the two that
mattered (a 500's reason reaching the client, money written as shown rather
than exactly) were missed because the fixture printed only a 500's status and
every amount had two places, and are caught now; converting a default before
the handler is equivalent, the handler's own lock converting it anyway. Step
B: eleven planted, ten caught; **taking the pattern check away stayed green**
because the oracle's only body had no money, datetime or duration, and the
date lock refuses everything the date pattern does. A body of every kind was
added and the oracle drives each route with one; it is caught now. A vector
of the wrong length is refused by `vector(3)`'s own lock, so its check is
equivalent.

## 9. Built: statuses and error pages (2026-12-01)

Matthew's rulings that night, on what §6 and §7 left open:

1. **A handler that raises answers first, then dies.** "What is most
   informative is best so it can be resolved": the 500 problem with a
   reference goes to the client, the message and trace to stderr under the
   reference, and then the error is raised again so the worker dies as
   let-it-crash says. web.bas returns `{ answer_then_raise, error }`;
   `webserver_call_handler` delivers the answer, then raises the snapshot
   (`error_raise_record`, split out of the `error` statement). Offline,
   `web.dispatch` answers the 500 and raises nothing.
2. **Per-route statuses need no spelling.** The document lists 400 where a
   request converts, 500 where an answer is declared, and each status a
   handler raises with a literal `web.problem(N, ...)` in its body (the
   DeadScan walker, given a call hook). One raised from a helper is answered
   and warned of once per route and status. An explicit list could be added
   after 1.0 without breaking anything.
3. **`error_page: fn`** is the one head option that is not a literal; naming a
   declared function evaluates nothing.

**Every error the server makes takes one path.** web.bas's `_render` turns a
problem into JSON or a page; the errors the webserver makes itself (400, 408,
413, 501, 504, a refused response) reach it through the server's own request
hook with an `error` field (`webserver_render_error`), so one renderer writes
them all, with the least problem written in C only when a raise is in
flight. Found on the way: a pool's workers' stderr was a pipe the supervisor
pumped into memory and never read, so a pooled worker's errors reached no
log; workers now write to the supervisor's stderr.


**Perturbations.** Twelve planted across web.bas and the C half; ten caught
at once. A 500 never delivered before the raise was caught only by `set -e`
ending the runner without a word (now a named status check), and a raising
`error_page` falling back to the designer's pages rather than the built-in
one stayed green because the server with an `error_page` had no designer
pages; it has, and both are caught.

## 10. Built: Swagger UI (increment 2, 2026-12-01)

As §3.2 and §7.2 said, with these settled while building:

1. **`ui` is a word of `openapi:`**, not a head option of its own
   (`openapi: { ui: "/docs" }`): it serves only that document, and a bare
   `ui:` would read as the `ui` module. Refused at load: a path not starting
   with `/`, `/` alone, one ending in `/`, one with a capture, the
   document's own path.
2. **The release is swagger-ui-dist 5.35.0** (2026-11-13, eighteen days old
   when taken). Five files, unchanged: the bundle, the style sheet, LICENSE,
   NOTICE and the bundle's notices; `SOURCE` records the tarball's sha256,
   `SHA256SUMS` each file's, `VERSION` the release. The standalone preset,
   source maps and Swagger's own page are left out: its top bar loads any
   URL a visitor types, which a server's documentation does not need.
3. **The page, start-up script and style are web.bas's**, each served from
   its own path, so a strict Content-Security-Policy needs no `unsafe-inline`.
   Swagger's online validator (`validator.swagger.io`, on by default) is off;
   the bundle names no other host it calls.
4. **Caching by path**: the bundle and style sheet sit under the release
   (`/docs/5.35.0/...`) and are `immutable`; the page, `init.js` and
   `branding.css` are `no-cache`, since they follow the server's options.
5. **Finding the files.** web.bas asks `_web.home(openapi)`, the directory of
   the file declaring its own function, and reads `web/swagger-ui/` there, so
   the tree, `GBASIC_PATH` and an installed stdlib all work; `make install`
   copies the directory. Files missing refuse the server at start.
6. **Branding** draws a header above Swagger's layout (logo, title, the
   accent as its top rule and the document's title colour) only when
   `branding:` is declared; without it the page is Swagger as it ships.

**Tests** (`tests/run_web_swagger.sh`): the files against their sums; the
refusals; each file served byte for byte with its type and cache headers;
the branded page escaped; an installed copy served from beside its own
`web.bas` (a `VERSION` only the copy has, so serving the tree's fails); and
headless Chrome, every name but 127.0.0.1 unresolvable, drawing the billing
document's title, version, eight routes and summaries, and the branded
server's page drawing its own route and none of billing's.

**Perturbations.** Fifteen planted (a layout needing the preset left out, no
preset, the page cached for good, the title unescaped, the style sheet's
path serving the bundle, a header with no branding, any verb answered, the
version dropped from the path, init.js pointed at the default document,
nosniff dropped, a `ui` ending in `/` admitted, missing files read as empty,
the logo dropped, the install rule dropped, the installed tier served from
the tree): all caught. The two layout faults are seen only by the render
tier: every byte served is right, and Swagger draws nothing.

## 11. Built: `auth: { scheme, check }` (2026-12-01)

§6.4 as ruled, with these settled while building (Matthew ruled the first
two the same day):

1. **A public route says so after its header**: `get "/health"( req )
   public`, a contextual word, on the route itself; `public` stays an
   ordinary name everywhere else. Two productions beside the header's two,
   zero conflicts. On a server with no `auth:` it is refused.
2. **The document and Swagger UI are public** unless
   `openapi: { public: false }`.
3. **`check` answers a record** (the principal) or `nothing`/`unknown`/
   `false` (a 401); anything else is a 500, since `with principal` takes a
   record and a string would be an identity nobody can read fields of.
4. **The route is found first, the login second, the body third**: 404 and
   405 are answered for anyone (a route's existence is in the public
   document anyway), and a stranger never sees a 400 describing a body.
5. **A server's files are behind the login** (the safe reading of "every
   route protected"); a site whose login page needs files outside it serves
   them from a public route.
6. **The scheme names, it does not read**: bearer and basic give the
   document an `http` scheme and the 401 its `WWW-Authenticate`; cookie an
   `apiKey` in the named cookie; client_cert `mutualTLS`. Reading a token is
   the check's own business (`crypto`'s JWT, a session table), so the check
   is the one place a login is decided.
7. **A raising check is a 500** named on stderr as "auth's check raised",
   then the worker dies as for a handler's raise.
8. **A stream** opens only for a login; the webserver runs its handler under
   the principal web.bas's login named (pushed around the call in C, as
   `with principal` does).

**Tests** (`tests/run_web_auth.sh`): offline answers by hand, nine
refusals together and a missing check at start, the three other schemes
and private documentation, the document held to OpenAPI 3.1, live over
curl (the challenge, a token, a file and a stream behind the login, the
stream's principal read from the server's log), valgrind; two programs in
tests/refusals for the new rule.

