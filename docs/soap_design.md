# SOAP client (`stdlib/soap.bas`)

Status: **increment 1 built 2026-11-29** (tests/run_soap.sh). Increment 2
(WSDL) designed 2026-11-30 and being built; 3 (WS-Security) is a proposal.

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

## 2. Increment 2: the WSDL (design 2026-11-30, being built)

```basic
load soap

svc = soap.service("https://vendor.example/quote?wsdl", unknown)
r = svc.call("GetQuote", { symbol: "ACME" })   ' { price: 12.50 (exact), when: a datetime, ... }
print soap.describe(svc)                       ' each operation, its parts and their types
```

### 2.1 What is read

- **`soap.service(wsdl, options)`**: `wsdl` is a URL (fetched by webclient),
  a `{file}`, or the WSDL's text. WSDL 1.1 only (2.0 is refused by name: almost
  no vendor serves it). `wsdl:import`, `xs:import` and `xs:include` are
  followed by `location`/`schemaLocation`, relative to the document that names
  them (a URL beside a URL, a file beside a file; text given directly has no
  place, so its relative locations are refused naming the option
  `base`); each document read once (an import cycle is not a loop), at most
  50. An import naming no location must be satisfied by a schema already in
  the WSDL, or is refused naming the namespace.
- **Which port**: the service's SOAP ports (soap or soap12 bindings; HTTP
  bindings are not SOAP and are passed over). One is taken without asking;
  several are refused unless options `port` (its name) or `version`
  ("1.1"/"1.2") leaves exactly one, the refusal listing them. The endpoint is
  the port's address unless options `endpoint` says otherwise (a WSDL served
  from a test machine names its own host). Other options as soap.client's:
  `headers`, `header`, `timeout`.
- **Style**: `document`/`literal`, wrapped (one part, an element named as
  the operation) and bare (each part an element). `rpc` is refused by name,
  `encoded` too (SOAP encoding, the old section 5 rules): both are rare now,
  and a refusal saying which is better than a guess. A part given by `type=`
  rather than `element=` (only meaningful under rpc) is refused with it.
- **XML Schema**, the subset WSDLs use: named and anonymous `complexType`
  with `sequence`, `all` and `choice` (nested), `element ref=`, `minOccurs`/
  `maxOccurs` (more than 1 is an array), `nillable`, `form`/
  `elementFormDefault`, `complexContent` `extension` (the base's fields
  first) and `restriction` (taken as the base), `simpleContent` (a value with
  attributes: the value), `simpleType` `restriction` (the base; an
  `enumeration`'s values kept and checked on the way out), `list` and
  `union` (text), `attribute` (read into the type, sent when given, read
  back as fields named `@name`), `any` and `anyType` (text or a node, as
  increment 1's `values`). `group` and `attributeGroup` refs are expanded.
  Anything else (`redefine`, `key`, substitution groups) is refused naming
  the construct and where it is, never skipped. Types are a table by
  `{namespace}name`, so a type that contains itself is read once.

### 2.2 A call

- **`svc.call(operation, args)`** (`soap.invoke(svc, operation, args)` the
  same): `args` is a record whose fields are the input's children by name,
  in any order; they are sent in the schema's order, each name qualified as
  the schema says, nested records for complex children, an array for a
  repeated one. A field the schema lacks is refused with the near miss and
  the fields there are; a child with `minOccurs` 1 or more that is absent is
  refused unless it is `nillable` (an `unknown` given is then sent as
  `xsi:nil`). A wrapped operation takes the wrapper's children; a bare one
  with one part takes that element's content, with several a record of parts.
- **Values out**, by the schema type: text as text; `boolean` true/false;
  the integer types a whole number in range (a fraction refused, not
  rounded); `decimal` the exact decimal's digits (an inexact number written
  by its shortest text); `float`/`double` the shortest text, `INF`, `-INF`,
  `NaN`; `date`, `time`, `dateTime` from gBASIC's date, time and datetime
  (a datetime written in UTC with `Z`); `duration` from a duration;
  `base64Binary`/`hexBinary` from text as bytes. A value that cannot be the
  type is refused naming the field and the type, before anything is sent.
  An enumeration's value must be one of its values.
- **Values back**: the output's children as a record, converted by type (the
  inverse: `xs:decimal` an exact decimal, the integer types exact integers,
  `dateTime` a UTC datetime, an offset applied; one written without an offset
  read as UTC and said once as a warning, since the service did not say),
  `xsi:nil` and an absent optional child `unknown`, a repeated child always an
  array (even of one, since the schema says it repeats). A wrapped
  operation's answer is the wrapper's children as a record, never unwrapped
  even when there is one (the shape does not change with the count). A
  value not of its type is raised naming the field, the type and the text:
  the service broke its own contract, and a guess would hide it.
- **Faults** raise as increment 1's do.
- **`soap.describe(svc)`** is the operations as text: each operation, its
  action, its input and output fields with their types, nesting indented.
  `svc.operations` is the same as data.

### 2.3 Shapes

The design's "types as shapes" is deferred: a shape is declared in source and
hoisted, and a type read from a WSDL at run time is not one. When it is
wanted, a WSDL could be turned into shape declarations as source text (a
generator), which a program then loads like any library.

### 2.4 How it is tested

The oracle is **zeep reading the same WSDLs**, never our reading:
`tests/soap/wsdl_oracle.py` prints each operation's input and output as zeep
built them (each element's name, namespace, type, occurs, nillable, nesting)
and the test compares `svc.operations` with it, over spyne's own WSDLs (1.1 and
1.2, the service grown to carry every built-in type, a nested and a repeated
complex type, an enumeration, an extension, an optional and a nillable
child) and hand-written WSDLs in the forms vendors write (.NET's: a WSDL
importing schemas by `schemaLocation`, `ArrayOfX` types, `q1:` prefixes;
Java's: `xs:import` across namespaces, `form="unqualified"`, `choice`,
attributes, `group` refs). Calls: every operation against spyne, which
validates each request against its schema, answers compared with zeep's
answers to the same calls (exact decimals by their digits, datetimes as
instants). Controls: an rpc and an encoded WSDL refused by name, an
unsupported construct refused by its name and place, a value of the wrong
type refused before anything is sent (the service records it sent nothing),
an answer of the wrong type raised (`/raw`).

## 3. Increment 3 (proposal): WS-Security

UsernameToken (text and digest) and a Timestamp first; then signed messages
(XML-DSig over exclusive c14n, which `xml.canonicalize` already does for SAML,
`x509_parse` for the certificate), held to python3-xmlsec. MTOM attachments
when a vendor needs them.
