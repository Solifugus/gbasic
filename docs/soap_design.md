# SOAP client (`stdlib/soap.bas`)

Status: **increment 1 built 2026-11-29** (tests/run_soap.sh). Increments 2
(WSDL) and 3 (WS-Security) are proposals.

Matthew, 2026-11-29: a SOAP client for outside vendors, or vendors'
applications run inside an organization; **no SOAP server** (a gBASIC program
serves REST).

## 1. Increment 1: the call

```basic
load soap

c = soap.client("https://vendor.example/quote", { version: "1.1" })
body = soap.element("GetQuote", { symbol: "ACME" }, { ns: "urn:quotes" })
r = soap.call(c, "urn:quotes#GetQuote", body, unknown)
v = soap.values(r)              ' { GetQuoteResult: { price: "12.50", ... } }
```

- **`soap.client(endpoint, options)`**: `version` (`"1.1"`, the default, or
  `"1.2"`), `headers` (HTTP headers, such as `Authorization`), `header` (SOAP
  Header blocks as XML text, sent with every call), `timeout` (seconds, 60).
  Any other option is refused by name.
- **`soap.element(name, content, options)`** makes XML text: a value is its
  text, escaped; an absence an empty element marked `xsi:nil`; a record a
  child element for each field in order (an array field repeats its element);
  an array of XML texts the children as made. Options `ns` (the element and
  its children in that namespace, as `elementFormDefault="qualified"` has
  it), `prefix` (`m`), `qualify: false` (children in no namespace, as
  `"unqualified"`), `attrs`. A name that is not an XML name is refused.
  **`soap.escape(text)`** is its escaping, for XML written by hand; a NUL is
  refused (XML has no such character).
- **`soap.call(c, action, body, options)`** posts the envelope and answers
  the Body's first element (an `xml` node), or `unknown` for an empty Body.
  SOAP 1.1 names the action in `SOAPAction` (quoted, as the specification
  writes it), 1.2 in the content type. `options.header` adds Header blocks
  for this call. **`soap.envelope(c, body, header)`** and
  **`soap.http_headers(c, action)`** are what it sends, for a program or test
  that needs to see them.
- **A Fault raises**, at any HTTP status (a fault sent with 200 is still a
  fault): the message `soap.call: <endpoint> answered a fault: <code>:
  <reason>`, and `error.details` `{ fault, subfault, reason, actor, detail,
  status, version }` (`fault` and `subfault` the codes as sent, such as
  `soap:Client`; `actor` 1.1's `faultactor` or 1.2's `Node`; `detail` the
  Detail's content as XML text). Not `code`: a raised record's `code` is
  `error.code` itself.
- **Anything else is raised saying what came back**: an HTTP error page, text
  that is not XML, XML that is not an envelope (each with the status and the
  start of the body), an envelope of the other version (naming the option
  that fixes it), an envelope with no Body.
- **`soap.reply(c, status, text)`** reads an HTTP answer as `call` does, for
  a transport other than webclient.
- **`soap.values(node)`** reads an element's content: a child holding only
  text is that text, **exactly** (spaces kept: `xml.text` trims), `xsi:nil`
  is `unknown`, one holding elements a record of them, a repeated name an
  array; attributes are left out (read them from the node). Text stays text:
  which part is a number or a date is the WSDL's, increment 2.

### 1.1 How it is tested

The service is not ours: `tests/soap/service.py` is **spyne**, serving the
same operations as 1.1 and 1.2 and validating every request against its
schema, so an envelope we get wrong is refused rather than read generously
(the control sends an element the schema lacks, and unqualified children:
both refused). **zeep**, an independent client, makes the same 26 calls from
the services' WSDL, and every answer must be its answer (fault codes by local
name, since each side writes its own prefix). A `/raw` endpoint records the
bytes and headers sent and answers what spyne never would (a 1.2 fault with
every part, an HTML 404, text, the other version, a fault at 200, no Body).
Seven perturbations of the library were each found: values trimmed, the
action unquoted, a 1.2 fault read as 1.1, `&` unescaped, the version
unchecked, children unqualified, a fault at 200 answered.

## 2. Increment 2 (proposal): the WSDL

A service made from a WSDL 1.1 document (its URL or text) reads it (and its imported
schemas) into its operations: each one's action, its input and output parts
and their XML Schema types, the binding's version and style
(document/literal wrapped first; rpc/encoded is old and refused by name).
Then `svc.call("GetQuote", { symbol: "ACME" })` builds the body from the
schema (names, order, namespace qualification) and converts the answer by
the types (`xs:decimal` exact, `xs:dateTime` a datetime, `xs:int` a number),
each type held to zeep's reading of the same WSDL. The types as shapes, so
`json_schema` and the locks apply.

## 3. Increment 3 (proposal): WS-Security

UsernameToken (text and digest) and a Timestamp first; then signed messages
(XML-DSig over exclusive c14n, which `xml.canonicalize` already does for SAML,
`x509_parse` for the certificate), held to python3-xmlsec. MTOM attachments
when a vendor needs them.
