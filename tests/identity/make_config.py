#!/usr/bin/env python3
"""Write a G-Integrator configuration in `notation` (docs/identity_1_1_design.md §9a).

The suite writes configurations rather than committing them because two of the
three values -- the fixture provider's port and the working directory -- are
chosen at run time. What is NOT chosen here is the spelling: the type tag
follows the key (`socket {file}:`), which is `notation`'s own form and the one
§9a's example uses, so a configuration this writes is read by the same reader a
deployment's hand-written one is.

  make_config.py PROVIDER_DIR OUT.gbn TRANSPORT [SOCKET] [STORE]

A client secret is written to a file of its own and named with a `{file}` tag,
because that is the spelling §9a shows: the secret lives behind its own
permissions and never in the configuration text.
"""
import json
import os
import sys


def main() -> int:
    prov_dir, out, transport = sys.argv[1], sys.argv[2], sys.argv[3]
    socket = sys.argv[4] if len(sys.argv) > 4 else ""
    store = sys.argv[5] if len(sys.argv) > 5 else ""
    with open(os.path.join(prov_dir, "provider.json")) as f:
        cfg = json.load(f)

    secret_file = out + ".secret"
    with open(secret_file, "w") as f:
        f.write(cfg["client_secret"] + "\n")
    os.chmod(secret_file, 0o600)

    lines = ["{", '  transport: "%s",' % transport]
    if socket:
        lines.append('  socket {file}: "%s",' % socket)
    if store:
        lines.append('  store {file}: "%s",' % store)
    lines += [
        '  application: "identity-suite",',
        # DELIBERATELY NOT THE DEFAULTS (1800 / 43200). A configuration whose
        # numbers happen to equal the built-in ones proves nothing about having
        # been read; 1500 and 39600 could only have come from this file.
        '  session: { idle {duration}: "25 minutes", absolute {duration}: "11 hours" },',
        "  providers: {",
        "    fixture: {",
        '      flow: "oidc",',
        '      issuer: "%s",' % cfg["issuer"],
        '      authorization_endpoint: "%s/authorize",' % cfg["base"],
        '      token_endpoint: "%s/token",' % cfg["base"],
        '      jwks_uri: "%s/jwks",' % cfg["base"],
        '      client_id: "%s",' % cfg["client_id"],
        '      client_secret {file}: "%s",' % secret_file,
        '      redirect_uri: "%s",' % cfg["redirect_uri"],
        '      scopes: ["openid", "email"]',
        "    }",
        "  }",
        "}",
    ]
    with open(out, "w") as f:
        f.write("\n".join(lines) + "\n")
    print(out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
