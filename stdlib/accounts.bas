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
' which is named rather than hidden: `new_verifier` and `new_recovery_codes`
' draw randomness, because a verifier that a caller could predict is not one.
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
                 recent_authentication: 300,
                 recovery_codes: 10,
                 recovery_length: 10,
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
