' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' accounts -- local credentials and factors: the POLICY, and nothing that
' persists it.
'
' docs/identity_1_1_design.md is the contract, and increment 3 of §12 is this
' library's scope: registration, password verification, per-attempt rate
' limiting, uniform responses, TOTP enrollment with atomically persisted replay
' state, single-use recovery codes with protected verifiers, recent
' authentication before a factor changes, and notify-and-revoke after recovery.
'
' IT SITS WHERE `oidc` SITS: inside the authority, not in the application. An
' application that verified its own password would hold the verifier and would
' be the place the rate limit lived, which is the arrangement §7 exists to
' prevent. `identity` never loads this file; the core does.
'
' EVERY FUNCTION HERE IS PURE, with the one exception the work cannot avoid and
' which is named rather than hidden: `new_verifier`, `new_totp`,
' `new_recovery_codes` and `seal_secret` draw randomness, because a verifier, a
' shared secret, a recovery code or a nonce that a caller could predict is not
' one.
' Nothing here reads the clock, opens a store or sends anything -- an instant
' and the rows arrive as arguments. That is what lets the suite judge a verdict
' against a stated moment instead of against whatever the machine thought the
' time was, and it is why the replay state is DECIDED here and PERSISTED by the
' core: only the core can make the write conditional, and a counter stored
' unconditionally is a code that can be presented twice.
'
' THE UNIFORM ANSWER IS A VALUE, NOT A CONVENTION. §11 asks that an unknown
' account and a wrong secret be indistinguishable. Two branches that each build
' their own refusal are two branches that drift, so both return `denied()` and
' the suite compares the two answers BYTE FOR BYTE.
library accounts

    load otp

    ' The interface major, as §3 versions everything else.
    function interface_version()
        return 1
    end function

    ' ---- policy, in one place so the doc and the code cannot disagree -------
    ' A realm overrides these; the core merges, because a realm's policy is a
    ' stored record and this library never reads storage.
    function defaults()
        return { minimum_length: 12,
                 maximum_length: 1024,
                 attempt_window: 900,
                 attempt_ceiling: 10,
                 source_ceiling: 50,
                 factor_ceiling: 5,
                 application_credential_seconds: 604800,
                 recent_authentication: 300,
                 recovery_codes: 10,
                 recovery_bytes: 16,
                 recovery_ceiling: 5,
                 totp_digits: 6,
                 totp_step: 30,
                 totp_window: 1 }
    end function

    ' Merge a caller's options over the defaults. `unknown` and `nothing` both
    ' mean "said nothing", because a caller reaching a field that is not there
    ' gets `unknown` while one passing no options at all gets `nothing`, and in
    ' gBASIC those are different values (otp.bas carries the same note).
    function policy( options = nothing )
        p = defaults()
        if is_record(options) then
            for each k in keys(options)
                v = options[k]
                if not is_unknown(v) and not is_nothing(v) then
                    if is_unknown(p[k]) then
                        _refuse("OPTION", "accounts: no policy field is named `" + k + "`; the fields are " + join(keys(defaults()), ", "))
                    end if
                    p[k] = v
                end if
            next
        end if
        return p
    end function

    ' ---- the account name ---------------------------------------------------
    ' Two spellings of one address must be ONE account, or an attacker
    ' registers the other spelling. Case is folded and the edges trimmed; the
    ' interior is left alone, because a local part is the provider's business
    ' and this library is not an address parser.
    function normalize_account( account )
        if not is_string(account) then
            _refuse("ACCOUNT", "accounts: an account name is text, and this was given " + type(account))
        end if
        return lower(trim(account))
    end function

    ' ---- registration --------------------------------------------------------
    ' A SENTENCE OR THE EMPTY TEXT, never a raise: whether a password is
    ' acceptable is an answer the core gives a person, and a raise would make
    ' every caller catch to say it. The checks are the ones that can be made
    ' without a word list: length, and a NUL, which `password_hash` refuses
    ' outright because crypt(3) takes a C string -- so it is refused HERE with
    ' a sentence about the password rather than there with one about C.
    function password_problem( secret, p )
        if not is_string(secret) then
            return "a password is text"
        end if
        if len(secret) < p.minimum_length then
            return "a password must be at least " + string(p.minimum_length) + " characters, and this one is " + string(len(secret))
        end if
        if len(secret) > p.maximum_length then
            return "a password must be at most " + string(p.maximum_length) + " characters, and this one is " + string(len(secret))
        end if
        if contains(secret, chr(0)) then
            return "a password cannot contain a zero byte"
        end if
        if trim(secret) = "" then
            return "a password cannot be blank"
        end if
        return ""
    end function

    ' What to store for a password. `version` and `cost` are written FROM THE
    ' FIRST COMMIT, which §15 asks for by name: the day the runtime takes a cost
    ' argument, a credential already says what it was made with and can be
    ' rehashed after a successful sign-in with no migration.
    function new_verifier( secret )
        h = password_hash(secret)
        return { verifier: h, version: interface_version(), cost: cost_of(h) }
    end function

    ' The parameter field the backend embedded, read from the hash ITSELF
    ' rather than from a table: it is then this build's answer about this
    ' credential, which is the comparison §15's rehash turns on.
    function cost_of( hash )
        if not is_string(hash) then
            return ""
        end if
        parts = split(hash, "$")
        if len(parts) < 4 then
            return ""
        end if
        return "$" + parts[1] + "$" + parts[2] + "$"
    end function

    ' ONE HASH, ANSWERING TWO QUESTIONS, made once when an authority starts:
    ' what this build's parameters are, and a verifier to spend time against
    ' when the account is unknown.
    '
    ' THE DECOY IS THE POINT. Without it an unknown account is answered without
    ' hashing anything and a known one is answered after 12 ms, so the uniform
    ' answer of §11 is uniform in words and enumerates accounts by the clock.
    ' The core verifies the presented password against this verifier when it
    ' found no credential, spending the same work and throwing the result away.
    ' tests/run_identity.sh states the two timings as a RATIO, never a figure.
    function baseline()
        h = password_hash(random_hex(16))
        return { decoy: h, cost: cost_of(h) }
    end function

    ' n random bytes as hex, so the decoy's own password is not a value
    ' anybody can present, and so a recovery code is drawn from the same place.
    function random_hex( n )
        return hex_encode(random_bytes(n))
    end function

    ' ---- verification ---------------------------------------------------------
    ' `{ ok, rehash }`. The rehash flag is §15's automatic upgrade: a credential
    ' whose recorded parameters are not this build's is rewritten after a
    ' SUCCESSFUL verification, when the password is in hand and the person is
    ' already waiting -- never on a failure, which would let an attacker time
    ' the difference.
    function verify_password( secret, credential, now_cost )
        if not is_record(credential) then
            return { ok: false, rehash: false }
        end if
        if not is_string(secret) then
            return { ok: false, rehash: false }
        end if
        if contains(secret, chr(0)) then
            return { ok: false, rehash: false }
        end if
        got = _attempt_verify(secret, credential.verifier)
        if not got.ok then
            return { ok: false, rehash: false }
        end if
        stored = ""
        if has(credential, "cost") then
            if is_string(credential.cost) then
                stored = credential.cost
            end if
        end if
        return { ok: got.matched, rehash: got.matched and stored != now_cost }
    end function

    ' `password_verify` raises on a stored hash it cannot read -- a truncated
    ' row, or one written by another backend -- and a raise here would be an
    ' unknown-account answer that differs from a wrong-password one. A FRAME OF
    ' ITS OWN, because `on error goto next` is frame-scoped: a refusal raised
    ' while it is armed in the same frame is recorded and stepped over, so the
    ' refusal has to be raised by a caller, not in here.
    function _attempt_verify( secret, verifier )
        on error goto next
        matched = password_verify(secret, verifier)
        if error then
            error.clear()
            return { ok: false, matched: false }
        end if
        return { ok: true, matched: matched }
    end function

    ' ---- the second factor (§2.4, §12 increment 3 step 2) ---------------------
    ' `otp` owns the arithmetic and the replay VERDICT; what lives here is the
    ' POLICY under which it is asked -- so a code typed at one authority is read
    ' the same way by every process serving the same store. A factor whose
    ' period differed between two processes would accept a code at one and
    ' refuse it at the other, which reads as a clock fault and is not one.
    function totp_options( p )
        return { digits: p.totp_digits, period: p.totp_step,
                 skew: p.totp_window, algorithm: "sha1" }
    end function

    ' A new shared secret, and the URI an authenticator app scans as a QR code.
    ' DRAWS RANDOMNESS, which is the second of this library's two named
    ' exceptions to purity: a secret a caller could predict is not one.
    '
    ' `issuer` and `account` are what the person reads in their app, so they are
    ' the authority's name and the account name rather than identifiers.
    function new_totp( issuer, account, p )
        spec = { issuer: issuer, account: account, secret: otp.secret(20) }
        o = totp_options(p)
        for each k in keys(o)
            spec[k] = o[k]
        next
        return { secret: spec.secret, uri: otp.uri(spec),
                 digits: o.digits, period: o.period, algorithm: o.algorithm }
    end function

    ' The verdict on a presented code: `{ ok, counter, code }`, otp's own.
    ' `last_counter` is passed through rather than defaulted, for otp.bas's
    ' stated reason -- the argument easiest to forget is the one replay turns
    ' on -- and the counter it answers is what the core must then persist
    ' CONDITIONALLY. A counter stored unconditionally is a code that can be
    ' presented twice, which is why this library decides and does not write.
    function check_code( secret, typed, last_counter, at, p )
        return otp.check(secret, typed, last_counter, at, totp_options(p))
    end function

    ' A code that is simply wrong is an ANSWER, as a wrong password is: the
    ' person holding the session has already identified themselves, so there is
    ' nothing here for an attacker to enumerate, and somebody who mistyped six
    ' digits needs to be told so rather than to catch a refusal. A code that was
    ' ALREADY SPENT is refused by name instead (§3's table), because a correct
    ' code presented twice is a replay and not a typing mistake.
    function bad_code()
        return { ok: false, session: nothing, principal: nothing,
                 strength: nothing, reason: "that code is not right" }
    end function

    ' ---- secrets at rest (§5, and Matthew's ruling of 2026-12-29) -----------
    ' A TOTP SECRET IS NOT A VERIFIER. A password is stored as something that
    ' cannot be turned back into the password; a shared secret has to be
    ' readable by the authority or it cannot make the code it is checking. So
    ' §5's row -- "TOTP secrets: encrypted at rest, which is itself a key, with
    ' its own rotation" -- is the only protection available, and it is required
    ' rather than optional: a factor's secret is sealed before it reaches
    ' storage, and the key comes from a provider the authority holds, never from
    ' the identity database.
    '
    ' AES-256-GCM, through the runtime's own libcrypto builtins. Nothing here
    ' implements a cipher; a cipher written in a standard library is a defect
    ' waiting for its first ciphertext.
    '
    ' THE KEY AND THE CONTEXT ARE BOTH AUTHENTICATED. The additional data binds
    ' a sealed secret to its key version AND to the row it belongs in, so a
    ' sealed secret cannot be lifted from one principal's row and dropped into
    ' another's: the open fails rather than handing the second principal the
    ' first one's factor. It costs nothing, and the alternative is a defect that
    ' only shows up in the hands of somebody who can already write to the table.
    function seal_secret( secret, key, version, context )
        if not is_string(secret) or secret = "" then
            _refuse("SECRET", "accounts: a secret to seal is non-empty text")
        end if
        nonce = random_bytes(12)
        blob = aes_gcm_encrypt(key, nonce, secret, _aad(version, context))
        return { sealed: _seal_prefix() + string(version) + "." +
                         base64url_encode(nonce) + "." + base64url_encode(blob),
                 version: version }
    end function

    ' `{ ok, secret }`, NEVER A RAISE: a sealed secret that will not open is a
    ' fact the core has to report differently from "that code is wrong", and a
    ' raise out of here would reach a caller through whichever frame happened to
    ' have `on error goto next` armed. The core turns `ok: false` into a named
    ' refusal that says the key is the problem.
    function open_secret( sealed, key, context )
        v = sealed_version(sealed)
        if v = 0 then
            return { ok: false, secret: "" }
        end if
        parts = split(sealed, ".")
        if len(parts) != 4 then
            return { ok: false, secret: "" }
        end if
        nonce = base64url_decode(parts[2])
        blob = base64url_decode(parts[3])
        if is_unknown(nonce) or is_unknown(blob) then
            return { ok: false, secret: "" }
        end if
        return _attempt_open(key, nonce, blob, _aad(v, context))
    end function

    ' The key version a sealed secret needs, or 0 for text that is not one.
    ' READ FROM THE SECRET ITSELF as well as recorded in its row: the row's
    ' column is what a rotation queries, and this is what the open is held to,
    ' so neither can be believed over the sealed bytes.
    function sealed_version( sealed )
        if not is_string(sealed) then
            return 0
        end if
        if not starts_with(sealed, _seal_prefix()) then
            return 0
        end if
        parts = split(sealed, ".")
        if len(parts) != 4 then
            return 0
        end if
        v = number(parts[1])
        if not is_number(v) then
            return 0
        end if
        return v
    end function

    function is_sealed( text )
        return sealed_version(text) > 0
    end function

    ' The row a sealed secret belongs in, as authenticated data. A principal and
    ' a kind, because those two are the primary key of the row it is stored in.
    function seal_context( principal, kind )
        return string(principal) + "|" + string(kind)
    end function

    function _seal_prefix()
        return "gbid1."
    end function

    function _aad( version, context )
        return _seal_prefix() + string(version) + "|" + string(context)
    end function

    ' `aes_gcm_decrypt` RAISES on a wrong key, a wrong context or a tampered
    ' blob, which is the behaviour to want -- and a frame of its own, because
    ' `on error goto next` is frame-scoped and a refusal raised while it is
    ' armed in the same frame is recorded and stepped over.
    function _attempt_open( key, nonce, blob, aad )
        on error goto next
        plain = aes_gcm_decrypt(key, nonce, blob, aad)
        if error then
            error.clear()
            return { ok: false, secret: "" }
        end if
        return { ok: true, secret: plain }
    end function

    ' ---- recovery codes (§12 increment 3 step 3) ---------------------------
    ' TEN INDEPENDENTLY GENERATED 128-BIT CODES, hashed individually, shown
    ' once (Matthew, 2026-12-29). Independent because a set derived from one
    ' seed is one secret wearing ten hats: an attacker who learns the seed
    ' learns every code, and the whole point of ten is that spending one leaves
    ' nine. 128 bits because a recovery code is a password that bypasses a
    ' factor, and it is never typed from memory, so there is no reason to make
    ' it guessable for the sake of being short.
    '
    ' GROUPED FOR READING, and the grouping is not part of the secret: a person
    ' copies these onto paper, and `normalize_code` takes back whatever they
    ' type, in any case, with the separators they saw or without them.
    function new_recovery_codes( p )
        out = []
        for i = 1 to p.recovery_codes
            append(out, _grouped(random_hex(p.recovery_bytes)))
        next
        return out
    end function

    ' What a presented code is compared as: separators and case are presentation
    ' and the code is the hex underneath. Trimmed, because a pasted code brings
    ' white space with it and refusing somebody's correct code over a trailing
    ' space is a support call rather than a security property.
    function normalize_code( typed )
        if not is_string(typed) then
            return ""
        end if
        return lower(replace(replace(trim(typed), "-", ""), " ", ""))
    end function

    ' `mid` is 0-BASED in this runtime, which cost a code its first hex digit
    ' when this was written with the 1 every other BASIC wants: the group walk
    ' started at character two and the last group came up short, so a code was
    ' 31 digits and not 32. The fixture counts the digits now.
    function _grouped( hex )
        out = []
        i = 0
        while i < len(hex)
            append(out, mid(hex, i, 8))
            i = i + 8
        end while
        return join(out, "-")
    end function

    ' ---- recent authentication ------------------------------------------------
    ' §3's table refuses `present_factor` on a session that was not recently
    ' authenticated, and §12 asks the same before a factor CHANGES. Both are this
    ' one question, asked of the login's own age: a session that has been alive
    ' for a week is a cookie somebody may have taken, and presenting a factor or
    ' enrolling one is exactly where that matters.
    '
    ' Measured from the LOGIN, not from the last request, which is why rotation
    ' carries `created` forward: a session that stays busy is not thereby
    ' recently authenticated.
    function recently_authenticated( login_at, at, p )
        if not is_number(login_at) or not is_number(at) then
            return false
        end if
        return (at - login_at) <= p.recent_authentication
    end function

    ' ---- the uniform answer -----------------------------------------------------
    ' ONE value for every way a sign-in can fail to identify somebody: an
    ' unknown account, a wrong password, a disabled principal, a realm that
    ' forbids the method. The suite compares the unknown-account answer and the
    ' wrong-password answer byte for byte, so a branch that grew a reason of its
    ' own fails rather than enumerating accounts.
    function denied()
        return { ok: false, session: nothing, principal: nothing,
                 strength: nothing, reason: "the account or password is wrong" }
    end function

    ' A rate-limit refusal is a DIFFERENT answer on purpose: it says nothing
    ' about whether the account exists -- an attacker learns only that this
    ' account name has been tried too often, which they already know, having
    ' tried it -- and a person who has forgotten their password needs to be told
    ' to wait rather than told again that it is wrong.
    function throttled( retry_after )
        return { ok: false, session: nothing, principal: nothing,
                 strength: nothing, retry_after: retry_after,
                 reason: "too many attempts; try again in " + string(retry_after) + " seconds" }
    end function

    ' ---- per-attempt rate limiting -----------------------------------------------
    ' The ARITHMETIC, over rows the core read. `attempts` is a list of records
    ' with `at` (epoch seconds) and `ok`; `at` is the instant of this attempt.
    ' Only FAILURES count: a person signing in correctly forty times in a
    ' minute is a busy person, and counting successes would let one make the
    ' next one wait.
    '
    ' TWO CEILINGS, because one is a denial of service. Keyed on the account
    ' alone, an attacker who knows an address can lock its owner out by failing
    ' against it; keyed on the source alone, a shared office address locks out
    ' colleagues. The core asks twice -- once for this account, once for this
    ' source -- and this function is told which ceiling to apply.
    function rate_verdict( attempts, at, ceiling, window )
        if not is_array(attempts) then
            _refuse("ATTEMPTS", "accounts: a rate verdict is reached over an array of attempts, and this was given " + type(attempts))
        end if
        counted = 0
        oldest = 0
        for each a in attempts
            if _failed_within(a, at, window) then
                counted = counted + 1
                if oldest = 0 or a.at < oldest then
                    oldest = a.at
                end if
            end if
        next
        if counted < ceiling then
            return { allowed: true, counted: counted, retry_after: 0 }
        end if
        ' Until the OLDEST counted failure leaves the window, not a fixed
        ' sleep: a fixed one lets an attacker spend the ceiling, wait it out and
        ' spend it again, which is a rate of ceiling-per-sleep forever.
        wait = (oldest + window) - at
        if wait < 1 then
            wait = 1
        end if
        return { allowed: false, counted: counted, retry_after: wait }
    end function

    function _failed_within( a, at, window )
        if not is_record(a) then
            return false
        end if
        if not has(a, "at") or not has(a, "ok") then
            return false
        end if
        if a.ok then
            return false
        end if
        return a.at > (at - window)
    end function

    ' ---- refusals ------------------------------------------------------------
    ' A text `code` on a structured raise is silently dropped by this runtime --
    ' it reaches neither error.code nor error.details -- so the named code of
    ' §11 travels as `error.details.failure`, which is what every other library
    ' here does.
    function _refuse( failure, message )
        error { message: message, source: "accounts", failure: failure }
    end function

end library
