' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' identity_store_gsql -- G-SQL as the first storage implementation behind the
' authority's store driver (docs/identity_1_1_design.md §5).
'
' THIS IS THE ONLY FILE IN G-INTEGRATOR THAT KNOWS A TABLE NAME OR WRITES SQL.
' §5 says it plainly: "The authority core calls a narrow store driver; it never
' writes SQL, and the driver never makes policy." So nothing here decides what
' a session's deadlines are, whether an identity may register, or what strength
' an authentication earned -- it is handed those and persists them. The
' division is what lets a replicated or remote store arrive later without the
' core changing, and tests/run_identity.sh's `surface` tier is what holds it.
'
' EVERY STATEMENT IS A BLOCK, not a string, because a block is fixed text in
' the file: nothing a user types can become part of a statement, and the SQL is
' checked when the library loads rather than when a login is attempted. The
' `database idstore()` role is how that is possible at all with a path chosen
' by the deployment -- a block declared against a role is given its connection
' at use (docs/gsql_block_connection_design.md).
library identity_store_gsql

    load gsql

    ' A ROLE, not a file: the path is the deployment's (§9a), so the blocks
    ' below are bound to a connection when they run.
    database idstore()

    ' ---- the schema (§5's tables) -----------------------------------------
    ' `transaction` is a reserved word in SQL, so the login transaction's table
    ' is `login_transaction`; it is the only name that differs from §5's.
    sql _schema on idstore
        create table realm (
            id text primary key,
            kind text,
            methods text,
            idle_seconds integer,
            absolute_seconds integer,
            returns text,
            created datetime
        );
        create table principal (
            id text primary key,
            realm text,
            kind text,
            state text,
            created datetime
        );
        create table credential (
            principal text,
            kind text,
            verifier text,
            version integer,
            cost text,
            created datetime,
            last_used datetime,
            last_counter integer,
            key_version integer,
            expires datetime,
            primary key (principal, kind)
        );
        create table linked_identity (
            realm text,
            issuer text,
            subject text,
            principal text,
            namespace text,
            linked_at datetime,
            primary key (realm, issuer, subject)
        );
        create table session (
            id text primary key,
            principal text,
            realm text,
            created datetime,
            last_seen datetime,
            idle_deadline datetime,
            absolute_deadline datetime,
            strength text,
            device text,
            factor_at datetime,
            revoked_at datetime
        );
        create table login_transaction (
            id text primary key,
            realm text,
            provider text,
            verifier text,
            state text,
            nonce text,
            binding text,
            redirect_uri text,
            return_to text,
            operation text,
            expires datetime,
            consumed_at datetime
        );
        create table claim (
            hash text primary key,
            realm text,
            issuer text,
            subject text,
            email text,
            email_verified integer,
            attributes text,
            strength text,
            expires datetime,
            consumed_at datetime
        );
        create table audit (
            id text primary key,
            actor text,
            action text,
            subject text,
            outcome text,
            at datetime,
            detail text
        );
        create table attempt (
            id text primary key,
            realm text,
            account text,
            method text,
            source text,
            at datetime,
            ok integer
        );
        -- TEN ROWS PER PRINCIPAL, each hashed on its own (increment 3 step 3).
        -- A set derived from one seed would be one secret wearing ten hats, so
        -- these are ten independent values, and consumed_at is what makes
        -- spending one atomic.
        create table recovery_code (
            id text primary key,
            realm text,
            principal text,
            verifier text,
            version integer,
            cost text,
            created datetime,
            consumed_at datetime
        );
        -- WHAT THE AUTHORITY SAYS HAPPENED, for an application to deliver. The
        -- authority has no mailer and section 5 gives it none: a notice is
        -- recorded here, durably, and handed back to the caller. The authority
        -- knows a recovery code was used; only the application knows the
        -- address to tell about it.
        create table notice (
            id text primary key,
            realm text,
            principal text,
            kind text,
            at datetime,
            detail text
        );
        -- THE ORGANIZATIONAL HALF (increment 4). A tenant, who belongs to it,
        -- and what each of them may do there. `access_grant` and not `grant`,
        -- which is SQL's own word.
        --
        -- MEMBERSHIP IS A SEPARATE LOOKUP FROM IDENTITY, which is section 1's
        -- invariant: signing in establishes who somebody is, and belonging to a
        -- tenant is a second question with its own row. Nothing collapses the
        -- two, so an unrecognised identity arriving on an organization route
        -- cannot create a membership.
        create table organization (
            realm text,
            id text,
            name text,
            state text,
            created datetime,
            primary key (realm, id)
        );
        create table membership (
            realm text,
            organization text,
            principal text,
            role text,
            added_at datetime,
            removed_at datetime,
            primary key (realm, organization, principal)
        );
        -- A GRANT IS PER (TENANT, PRINCIPAL, OPERATION), with an optional
        -- resource: an empty resource is every resource of that operation, and
        -- a named one is only that. Revoked rather than deleted, so a grant
        -- that was once held is still answerable for.
        create table access_grant (
            id text primary key,
            realm text,
            organization text,
            principal text,
            operation text,
            resource text,
            granted_at datetime,
            revoked_at datetime
        );
        -- AN ADMINISTRATIVE GRANT IS NOT A TENANT GRANT, and it gets a table of
        -- its own rather than an access_grant row with an empty organization.
        -- The two scopes are different things: a tenant grant answers "may this
        -- person do this inside Acme", an administrative grant answers "may this
        -- APPLICATION do this to the realm". Overloading one table on an empty
        -- string is how a tenant question comes to be answered by a realm-wide
        -- row one day.
        create table admin_grant (
            id text primary key,
            realm text,
            application text,
            operation text,
            granted_at datetime,
            revoked_at datetime
        );
        create index session_of_principal on session (realm, principal);
        create index admin_of_application on admin_grant (realm, application);
        create index member_of_org on membership (realm, organization);
        create index grant_of_principal on access_grant (realm, organization, principal);
        create index recovery_of_principal on recovery_code (realm, principal);
        create index notice_of_principal on notice (realm, principal);
        create index attempt_by_account on attempt (realm, account);
        create index attempt_by_source on attempt (realm, source);
        create index transaction_by_state on login_transaction (state)
    end sql

    ' ---- realms ------------------------------------------------------------
    sql _put_realm on idstore
        insert into realm (id, kind, methods, idle_seconds, absolute_seconds, returns, created)
        values (:id, :kind, :methods, :idle_seconds, :absolute_seconds, :returns, :created)
    end sql

    sql _read_realm on idstore
        select id, kind, methods, idle_seconds, absolute_seconds, returns, created
        from realm where id = :id
    end sql

    ' ---- principals --------------------------------------------------------
    sql _put_principal on idstore
        insert into principal (id, realm, kind, state, created)
        values (:id, :realm, :kind, :state, :created)
    end sql

    sql _read_principal on idstore
        select id, realm, kind, state, created from principal where id = :id
    end sql

    ' ---- sessions ----------------------------------------------------------
    sql _create_session on idstore
        insert into session (id, principal, realm, created, last_seen,
                             idle_deadline, absolute_deadline, strength, device,
                             factor_at, revoked_at)
        values (:id, :principal, :realm, :created, :last_seen,
                :idle_deadline, :absolute_deadline, :strength, :device,
                :factor_at, null)
    end sql

    sql _read_session on idstore
        select id, principal, realm, created, last_seen, idle_deadline,
               absolute_deadline, strength, device, factor_at, revoked_at
        from session where id = :id
    end sql

    ' The new idle deadline is PASSED IN, never computed here: when a session
    ' next falls idle is policy, and policy is the core's (§5).
    sql _touch_session on idstore
        update session set last_seen = :seen_at, idle_deadline = :idle_deadline
        where id = :id and revoked_at is null
    end sql

    sql _revoke_session on idstore
        update session set revoked_at = :at where id = :id and revoked_at is null
    end sql

    sql _revoke_principal_sessions on idstore
        update session set revoked_at = :at
        where realm = :realm and principal = :principal and revoked_at is null
    end sql

    ' ---- login transactions ------------------------------------------------
    sql _put_transaction on idstore
        insert into login_transaction (id, realm, provider, verifier, state, nonce,
                                       binding, redirect_uri, return_to, operation,
                                       expires, consumed_at)
        values (:id, :realm, :provider, :verifier, :state, :nonce,
                :binding, :redirect_uri, :return_to, :operation, :expires, null)
    end sql

    ' TAKING IS CONSUMING, AND THE UPDATE IS WHAT DECIDES IT. The claim on the
    ' row is made by an UPDATE whose WHERE clause includes `consumed_at is
    ' null`, so of two callers presenting the same state at the same moment,
    ' exactly one changes a row and the other is told nothing was there. A
    ' select-then-update would let both through, which is the whole defect
    ' single use exists to prevent (§5, §12's replay tier).
    sql _consume_transaction on idstore
        update login_transaction set consumed_at = :at
        where state = :state and consumed_at is null
    end sql

    sql _read_transaction_by_state on idstore
        select id, realm, provider, verifier, state, nonce, binding, redirect_uri,
               return_to, operation, expires, consumed_at
        from login_transaction where state = :state
    end sql

    ' ---- verified external claims (§9b's reference) ------------------------
    sql _put_claim on idstore
        insert into claim (hash, realm, issuer, subject, email, email_verified,
                           attributes, strength, expires, consumed_at)
        values (:hash, :realm, :issuer, :subject, :email, :email_verified,
                :attributes, :strength, :expires, null)
    end sql

    sql _consume_claim on idstore
        update claim set consumed_at = :at
        where hash = :hash and consumed_at is null
    end sql

    sql _read_claim on idstore
        select hash, realm, issuer, subject, email, email_verified, attributes,
               strength, expires, consumed_at
        from claim where hash = :hash
    end sql

    ' ---- linked identities -------------------------------------------------
    sql _link_identity on idstore
        insert into linked_identity (realm, issuer, subject, principal, namespace, linked_at)
        values (:realm, :issuer, :subject, :principal, :namespace, :linked_at)
    end sql

    sql _find_linked on idstore
        select principal, namespace, linked_at from linked_identity
        where realm = :realm and issuer = :issuer and subject = :subject
    end sql

    ' The other direction: the account NAME a principal is known by under one
    ' issuer. Asked when a factor needs a label a person will recognise and a
    ' rate-limit key the password path already uses -- the same row read the
    ' way round the question comes.
    sql _linked_account on idstore
        select subject from linked_identity
        where realm = :realm and issuer = :issuer and principal = :principal
    end sql

    ' EVERY IDENTITY A PRINCIPAL SIGNS IN WITH -- what an account page lists
    ' (§13.2). The local account is in here too, under this authority's own
    ' issuer, because a local credential IS a linked identity (§20): one list,
    ' not a local one plus an external one that could disagree.
    sql _linked_of_principal on idstore
        select issuer, subject, namespace, linked_at from linked_identity
        where realm = :realm and principal = :principal
    end sql

    ' THE DEVICES A PERSON IS SIGNED IN ON, unrevoked and unexpired. The
    ' identifier is in the answer because signing ONE of them out is what the
    ' page is for -- and it grants nothing new: a caller holding any session of
    ' this principal can already revoke every one of them.
    sql _sessions_of_principal on idstore
        select id, device, strength, created, last_seen, idle_deadline,
               absolute_deadline
        from session
        where realm = :realm and principal = :principal and revoked_at is null
    end sql

    sql _unlink_all on idstore
        delete from linked_identity where realm = :realm and principal = :principal
    end sql

    ' CLOSURE revokes every grant a principal holds, in every tenant: the
    ' read is by principal ACROSS organizations, which is the one question the
    ' per-tenant read cannot answer.
    sql _revoke_all_grants on idstore
        update access_grant set revoked_at = :revoked_at
        where realm = :realm and principal = :principal and revoked_at is null
    end sql

    sql _delete_all_credentials on idstore
        delete from credential where principal = :principal
    end sql

    sql _close_principal on idstore
        update principal set state = :state where id = :id
    end sql

    sql _unlink_identity on idstore
        delete from linked_identity
        where realm = :realm and issuer = :issuer and subject = :subject
    end sql

    ' ---- credentials -------------------------------------------------------
    sql _put_credential on idstore
        insert into credential (principal, kind, verifier, version, cost, created,
                                last_used, last_counter, key_version, expires)
        values (:principal, :kind, :verifier, :version, :cost, :created,
                null, :last_counter, :key_version, :expires)
    end sql

    sql _read_credential on idstore
        select principal, kind, verifier, version, cost, created, last_used,
               last_counter, key_version, expires
        from credential where principal = :principal and kind = :kind
    end sql

    ' §15's automatic upgrade: the verifier and what it was made with, together,
    ' after a SUCCESSFUL verification. `last_counter` is deliberately untouched
    ' -- a password rehash must not reset a second factor's replay state.
    sql _rehash_credential on idstore
        update credential set verifier = :verifier, version = :version,
                              cost = :cost, last_used = :last_used
        where principal = :principal and kind = :kind
    end sql

    sql _touch_credential on idstore
        update credential set last_used = :last_used
        where principal = :principal and kind = :kind
    end sql

    ' THE ATOMIC REPLAY WRITE (§12 increment 3 step 2), and the reason the
    ' replay state is DECIDED in `accounts` and PERSISTED here: `last_counter <
    ' :counter` is in the WHERE, so of two processes presenting the same code at
    ' the same instant -- both of which read the same `last_counter` and both of
    ' which are arithmetically right -- exactly ONE changes a row. The other
    ' sees `rows_affected` 0 and is refused as the replay it is. A caller that
    ' wrote the counter unconditionally would let both in, which is the whole
    ' failure a second factor exists to prevent.
    sql _advance_counter on idstore
        update credential set last_counter = :counter, last_used = :last_used
        where principal = :principal and kind = :kind
          and last_counter < :counter
    end sql

    ' A FACTOR REPLACED IN ONE STATEMENT, so re-enrolling never leaves a
    ' principal with no factor at all: deleting the live row and inserting the
    ' new one would be two writes with a window between them, and a storage
    ' failure in that window would take a person's second factor away while
    ' telling them it had been replaced.
    sql _replace_credential on idstore
        update credential set verifier = :verifier, version = :version,
                              cost = :cost, created = :created,
                              last_counter = :last_counter,
                              key_version = :key_version, expires = :expires
        where principal = :principal and kind = :kind
    end sql

    sql _delete_credential on idstore
        delete from credential where principal = :principal and kind = :kind
    end sql

    ' ---- keys at rest (§5, §22) ---------------------------------------------
    ' THE SECOND HALF OF A ROTATION. The provider mints the new version; the
    ' authority re-seals what the old one protects, because only the authority
    ' can reach both the key and the credential. `key_version` is a COLUMN as
    ' well as being inside the sealed bytes, so "which rows still need the old
    ' key" is a question SQL can answer -- which is what makes a rotation
    ' finishable rather than hopeful.
    sql _reseal_credential on idstore
        update credential set verifier = :verifier, key_version = :key_version
        where principal = :principal and kind = :kind
    end sql

    sql _sealed_credentials on idstore
        select principal, kind, verifier, key_version from credential
        where key_version is not null and key_version < :below
    end sql

    ' ASKED BEFORE AN AUTHORITY WITH FRESHLY MINTED KEYS IS ALLOWED TO START.
    ' A new key file beside credentials that are already encrypted means the
    ' keys were LOST, not that this is a new deployment, and starting would
    ' leave every enrolled factor unreadable while looking like a clean start.
    sql _count_sealed on idstore
        select count(*) as n from credential where key_version is not null
    end sql

    ' ---- recovery codes (§12 increment 3 step 3) ----------------------------
    sql _put_recovery on idstore
        insert into recovery_code (id, realm, principal, verifier, version, cost,
                                   created, consumed_at)
        values (:id, :realm, :principal, :verifier, :version, :cost, :created, null)
    end sql

    sql _unspent_recovery on idstore
        select id, verifier, version, cost, created from recovery_code
        where realm = :realm and principal = :principal and consumed_at is null
    end sql

    ' CONSUMED, by the idiom `take_transaction` and `take_claim` already use and
    ' for the same reason: `consumed_at is null` is in the WHERE, so of two
    ' processes presenting one code exactly one spends it, whichever processes
    ' they are. The row count is the decision and the caller must read it.
    sql _consume_recovery on idstore
        update recovery_code set consumed_at = :at
        where id = :id and consumed_at is null
    end sql

    ' REGENERATION INVALIDATES THE PREVIOUS SET (Matthew, 2026-12-29): the old
    ' rows go, spent or not, so a list somebody wrote down last year cannot be
    ' used beside the list they wrote down today.
    sql _clear_recovery on idstore
        delete from recovery_code where realm = :realm and principal = :principal
    end sql

    ' ---- notices -------------------------------------------------------------
    sql _append_notice on idstore
        insert into notice (id, realm, principal, kind, at, detail)
        values (:id, :realm, :principal, :kind, :at, :detail)
    end sql

    sql _notices_for on idstore
        select id, kind, at, detail from notice
        where realm = :realm and principal = :principal
    end sql

    ' ---- attempts (§12 increment 3: per-attempt rate limiting) -------------
    ' The ROWS, counted by the core against a policy. Two reads rather than one
    ' with an `or`, because the two ceilings are different numbers and a single
    ' statement would make them one.
    sql _record_attempt on idstore
        insert into attempt (id, realm, account, method, source, at, ok)
        values (:id, :realm, :account, :method, :source, :at, :ok)
    end sql

    ' BY METHOD, because a password ceiling and a factor ceiling are different
    ' numbers over different work: three wrong codes are not three wrong
    ' passwords, and counting them together would let either lock the other out.
    sql _attempts_by_account on idstore
        select at, ok from attempt
        where realm = :realm and account = :account
          and method = :method and at > :since
    end sql

    ' AND NOT BY METHOD, deliberately. The source ceiling asks whether this
    ' address is misbehaving, and an address spending half its budget on
    ' passwords and half on codes is misbehaving by the same amount.
    sql _attempts_by_source on idstore
        select at, ok from attempt
        where realm = :realm and source = :source and at > :since
    end sql

    ' ---- organizations, membership and grants (increment 4) ----------------
    sql _put_organization on idstore
        insert into organization (realm, id, name, state, created)
        values (:realm, :id, :name, :state, :created)
    end sql

    sql _read_organization on idstore
        select realm, id, name, state, created from organization
        where realm = :realm and id = :id
    end sql

    sql _put_membership on idstore
        insert into membership (realm, organization, principal, role, added_at, removed_at)
        values (:realm, :organization, :principal, :role, :added_at, null)
    end sql

    ' A MEMBERSHIP COMES BACK rather than being inserted twice: somebody removed
    ' from a tenant and added again is the same membership, and a second insert
    ' would be refused by the primary key for the wrong reason.
    sql _restore_membership on idstore
        update membership set role = :role, added_at = :added_at, removed_at = null
        where realm = :realm and organization = :organization and principal = :principal
    end sql

    sql _read_membership on idstore
        select role, added_at from membership
        where realm = :realm and organization = :organization
          and principal = :principal and removed_at is null
    end sql

    sql _remove_membership on idstore
        update membership set removed_at = :removed_at
        where realm = :realm and organization = :organization
          and principal = :principal and removed_at is null
    end sql

    sql _members_of on idstore
        select principal, role, added_at from membership
        where realm = :realm and organization = :organization and removed_at is null
    end sql

    sql _put_grant on idstore
        insert into access_grant (id, realm, organization, principal, operation,
                                  resource, granted_at, revoked_at)
        values (:id, :realm, :organization, :principal, :operation,
                :resource, :granted_at, null)
    end sql

    ' WHAT THIS PRINCIPAL HOLDS IN THIS TENANT, unrevoked. The resource is
    ' matched by the CORE and not here: an empty resource means every resource
    ' of that operation, which is a policy rule rather than a row filter, and
    ' putting it in the WHERE would hide the rule in SQL nobody reads.
    sql _grants_for on idstore
        select id, operation, resource, granted_at from access_grant
        where realm = :realm and organization = :organization
          and principal = :principal and revoked_at is null
    end sql

    sql _revoke_grant on idstore
        update access_grant set revoked_at = :revoked_at
        where realm = :realm and organization = :organization
          and principal = :principal and operation = :operation
          and revoked_at is null
    end sql

    ' ---- administrative grants (§9b, increment 4 step 2) -------------------
    sql _put_admin_grant on idstore
        insert into admin_grant (id, realm, application, operation, granted_at, revoked_at)
        values (:id, :realm, :application, :operation, :granted_at, null)
    end sql

    sql _admin_grants_for on idstore
        select id, operation, granted_at from admin_grant
        where realm = :realm and application = :application and revoked_at is null
    end sql

    sql _revoke_admin_grant on idstore
        update admin_grant set revoked_at = :revoked_at
        where realm = :realm and application = :application
          and operation = :operation and revoked_at is null
    end sql

    ' ---- audit -------------------------------------------------------------
    sql _append_audit on idstore
        insert into audit (id, actor, action, subject, outcome, at, detail)
        values (:id, :actor, :action, :subject, :outcome, :at, :detail)
    end sql

    sql _count_sessions on idstore
        select count(*) as n from session
    end sql

    ' ========================================================================
    ' The driver verbs. Each takes the store first and answers a plain value.
    ' ========================================================================

    ' THE STORE CARRIES ITS OWN DRIVER, which is how §5's "G-SQL is the first
    ' implementation, not the interface" is true of the code and not only of
    ' the prose. gBASIC has no first-class libraries, but a qualified function
    ' IS a value, so the table below is this library's answer to the driver
    ' contract and the core calls `st.driver.read_session(st.handle, id)`
    ' without ever naming G-SQL. A second driver is a second library with a
    ' `driver()` of its own and nothing else to change.
    function open( path, options )
        return { kind: "gsql", interface: interface_version(),
                 handle: connect(path, options), driver: driver() }
    end function

    function driver()
        return { kind: "gsql", interface: interface_version(),
                 close: close, health: health,
                 put_realm: put_realm, read_realm: read_realm,
                 put_principal: put_principal, read_principal: read_principal,
                 create_session: create_session, read_session: read_session,
                 touch_session: touch_session, revoke_session: revoke_session,
                 revoke_principal_sessions: revoke_principal_sessions,
                 put_transaction: put_transaction, take_transaction: take_transaction,
                 put_claim: put_claim, take_claim: take_claim,
                 find_linked_identity: find_linked_identity,
                 linked_account: linked_account,
                 linked_of_principal: linked_of_principal,
                 sessions_of_principal: sessions_of_principal,
                 unlink_all: unlink_all,
                 revoke_all_grants: revoke_all_grants,
                 delete_all_credentials: delete_all_credentials,
                 close_principal: close_principal,
                 link_identity: link_identity, unlink_identity: unlink_identity,
                 put_credential: put_credential, read_credential: read_credential,
                 rehash_credential: rehash_credential,
                 touch_credential: touch_credential,
                 advance_counter: advance_counter,
                 replace_credential: replace_credential,
                 delete_credential: delete_credential,
                 reseal_credential: reseal_credential,
                 sealed_credentials: sealed_credentials,
                 count_sealed: count_sealed,
                 put_recovery_code: put_recovery_code,
                 unspent_recovery_codes: unspent_recovery_codes,
                 consume_recovery_code: consume_recovery_code,
                 clear_recovery_codes: clear_recovery_codes,
                 append_notice: append_notice,
                 notices_for: notices_for,
                 record_attempt: record_attempt,
                 attempts_by_account: attempts_by_account,
                 attempts_by_source: attempts_by_source,
                 put_admin_grant: put_admin_grant,
                 admin_grants_for: admin_grants_for,
                 revoke_admin_grant: revoke_admin_grant,
                 put_organization: put_organization,
                 read_organization: read_organization,
                 add_member: add_member, read_membership: read_membership,
                 remove_member: remove_member, members_of: members_of,
                 put_grant: put_grant, grants_for: grants_for,
                 revoke_grant: revoke_grant,
                 append_audit: append_audit }
    end function

    ' Connects -- and creates the schema when the database is new. `create:
    ' false` refuses a database that is not there, which is what a service
    ' wants in production and what §9d's nofallback tier measures.
    function connect( path, options )
        create = true
        if is_record(options) then
            if has(options, "create") then
                create = options.create
            end if
        end if
        wait = 10
        if is_record(options) then
            if has(options, "wait") then
                wait = options.wait
            end if
        end if
        db = gsql.connect(path, { create: create, wait: wait })
        if not _has_schema(db) then
            db.exec(_schema)
        end if
        return db
    end function

    ' The verb is QUALIFIED on purpose. `store.close()` here reaches the
    ' connection's own verb correctly, but this library defines a `close` of
    ' its own and warning 2101 is attributed to that one, so the call draws a
    ' false unused-result note (DOGFOOD.md, 2026-12-27). Naming the module
    ' leaves nothing to resolve.
    ' Like every other driver verb, this takes the HANDLE -- the connection --
    ' not the store record that carries it.
    function close( handle )
        gsql.close(handle)
        return nothing
    end function

    ' What the authority can honestly say about its storage. §5: "`health`
    ' exists so the failover tier has something honest to ask."
    function health( store )
        on error goto next
        rows = store.query(_count_sessions)
        if error then
            m = error.message
            error.clear()
            on error stop
            return { ok: false, reason: m, sessions: nothing }
        end if
        on error stop
        return { ok: true, reason: "", sessions: rows[0].n }
    end function

    function interface_version()
        return 1
    end function

    ' ---- realms ------------------------------------------------------------
    function put_realm( store, r )
        id = r.id
        kind = r.kind
        methods = json_encode(r.methods)
        idle_seconds = r.idle_seconds
        absolute_seconds = r.absolute_seconds
        returns = json_encode(r.returns)
        created = r.created
        store.exec(_put_realm)
        return nothing
    end function

    function read_realm( store, id )
        rows = store.query(_read_realm)
        if len(rows) = 0 then
            return nothing
        end if
        row = rows[0]
        return { id: row.id, kind: row.kind,
                 methods: json_decode(row.methods),
                 idle_seconds: row.idle_seconds,
                 absolute_seconds: row.absolute_seconds,
                 returns: json_decode(row.returns),
                 created: row.created }
    end function

    ' ---- principals --------------------------------------------------------
    function put_principal( store, p )
        id = p.id
        realm = p.realm
        kind = p.kind
        state = p.state
        created = p.created
        store.exec(_put_principal)
        return nothing
    end function

    function read_principal( store, id )
        rows = store.query(_read_principal)
        if len(rows) = 0 then
            return nothing
        end if
        return rows[0]
    end function

    ' ---- sessions ----------------------------------------------------------
    function create_session( store, s )
        id = s.id
        principal = s.principal
        realm = s.realm
        created = s.created
        last_seen = s.last_seen
        idle_deadline = s.idle_deadline
        absolute_deadline = s.absolute_deadline
        strength = s.strength
        device = _text(s, "device")
        ' WHEN A FACTOR WAS LAST PROVED ON THIS LOGIN, and `nothing` where none
        ' has been. §12 asks that replacing a factor need fresh proof of the
        ' existing one, and a session that merely signed in recently is not
        ' that -- so the proof is stamped on the session rather than inferred
        ' from its strength, which says only what the strongest thing was.
        factor_at = nothing
        if has(s, "factor_at") then
            factor_at = s.factor_at
        end if
        store.exec(_create_session)
        return s.id
    end function

    ' A SQL null reads back as `unknown`, not as `nothing` -- three-valued
    ' logic, correctly -- so an unrevoked session carries `revoked_at:
    ' nothing` out of this driver, and the core never has to know which of the
    ' two absences G-SQL uses.
    function read_session( store, id )
        rows = store.query(_read_session)
        if len(rows) = 0 then
            return nothing
        end if
        row = rows[0]
        return { id: row.id, principal: row.principal, realm: row.realm,
                 created: row.created, last_seen: row.last_seen,
                 idle_deadline: row.idle_deadline,
                 absolute_deadline: row.absolute_deadline,
                 strength: row.strength, device: _absent(row.device),
                 factor_at: _absent(row.factor_at),
                 revoked_at: _absent(row.revoked_at) }
    end function

    function touch_session( store, id, seen_at, idle_deadline )
        r = store.exec(_touch_session)
        return r.rows_affected
    end function

    function revoke_session( store, id, at )
        r = store.exec(_revoke_session)
        return r.rows_affected
    end function

    function revoke_principal_sessions( store, realm, principal, at )
        r = store.exec(_revoke_principal_sessions)
        return r.rows_affected
    end function

    ' ---- login transactions ------------------------------------------------
    function put_transaction( store, t )
        id = t.id
        realm = t.realm
        provider = t.provider
        verifier = t.verifier
        state = t.state
        nonce = t.nonce
        binding = t.binding
        redirect_uri = t.redirect_uri
        return_to = t.return_to
        operation = t.operation
        expires = t.expires
        store.exec(_put_transaction)
        return t.id
    end function

    ' CONSUMES. Answers the transaction exactly once for any number of
    ' presentations of the same state; every later caller is answered nothing,
    ' which is a refusal rather than a race.
    function take_transaction( store, state, at )
        r = store.exec(_consume_transaction)
        if r.rows_affected != 1 then
            return nothing
        end if
        rows = store.query(_read_transaction_by_state)
        if len(rows) = 0 then
            return nothing
        end if
        row = rows[0]
        return { id: row.id, realm: row.realm, provider: row.provider,
                 verifier: row.verifier, state: row.state, nonce: row.nonce,
                 binding: row.binding, redirect_uri: row.redirect_uri,
                 return_to: _absent(row.return_to), operation: row.operation,
                 expires: row.expires, consumed: true }
    end function

    ' ---- verified external claims -------------------------------------------
    function put_claim( store, c )
        hash = c.hash
        realm = c.realm
        issuer = c.issuer
        subject = c.subject
        email = _text(c, "email")
        email_verified = 0
        if _flag(c, "email_verified") then
            email_verified = 1
        end if
        attributes = json_encode(_opt_record(c, "attributes"))
        strength = c.strength
        expires = c.expires
        store.exec(_put_claim)
        return c.hash
    end function

    ' CONSUMES, for the same reason take_transaction does: §9b makes the
    ' reference the credential, so presenting one twice must fail the second
    ' time whichever process presents it.
    function take_claim( store, hash, at )
        r = store.exec(_consume_claim)
        if r.rows_affected != 1 then
            return nothing
        end if
        rows = store.query(_read_claim)
        if len(rows) = 0 then
            return nothing
        end if
        row = rows[0]
        return { hash: row.hash, realm: row.realm, issuer: row.issuer,
                 subject: row.subject, email: _absent(row.email),
                 email_verified: row.email_verified = 1,
                 attributes: json_decode(row.attributes),
                 strength: row.strength, expires: row.expires, consumed: true }
    end function

    ' ---- linked identities ---------------------------------------------------
    function find_linked_identity( store, realm, issuer, subject )
        rows = store.query(_find_linked)
        if len(rows) = 0 then
            return nothing
        end if
        return rows[0].principal
    end function

    function linked_account( store, realm, issuer, principal )
        rows = store.query(_linked_account)
        if len(rows) = 0 then
            return nothing
        end if
        return rows[0].subject
    end function

    function link_identity( store, l )
        realm = l.realm
        issuer = l.issuer
        subject = l.subject
        principal = l.principal
        namespace = _text(l, "namespace")
        linked_at = l.linked_at
        store.exec(_link_identity)
        return nothing
    end function

    function linked_of_principal( store, realm, principal )
        out = []
        for each row in store.query(_linked_of_principal)
            append(out, { issuer: row.issuer, subject: row.subject,
                          namespace: _absent(row.namespace),
                          linked_at: row.linked_at })
        next
        return out
    end function

    function sessions_of_principal( store, realm, principal )
        out = []
        for each row in store.query(_sessions_of_principal)
            append(out, { id: row.id, device: _absent(row.device),
                          strength: row.strength, created: row.created,
                          last_seen: row.last_seen,
                          idle_deadline: row.idle_deadline,
                          absolute_deadline: row.absolute_deadline })
        next
        return out
    end function

    function unlink_all( store, realm, principal )
        r = store.exec(_unlink_all)
        return r.rows_affected
    end function

    function revoke_all_grants( store, realm, principal, revoked_at )
        r = store.exec(_revoke_all_grants)
        return r.rows_affected
    end function

    function delete_all_credentials( store, principal )
        r = store.exec(_delete_all_credentials)
        return r.rows_affected
    end function

    function close_principal( store, id, state )
        r = store.exec(_close_principal)
        return r.rows_affected
    end function

    function unlink_identity( store, realm, issuer, subject )
        r = store.exec(_unlink_identity)
        return r.rows_affected
    end function

    ' ---- credentials ----------------------------------------------------------
    function put_credential( store, c )
        principal = c.principal
        kind = c.kind
        verifier = c.verifier
        version = c.version
        cost = _text(c, "cost")
        created = c.created
        last_counter = 0
        if has(c, "last_counter") then
            if is_number(c.last_counter) then
                last_counter = c.last_counter
            end if
        end if
        key_version = _key_version_of(c)
        expires = _opt_instant(c, "expires")
        store.exec(_put_credential)
        return nothing
    end function

    ' The rehash of §15, and a plain `last_used` touch for a verification that
    ' needed none. Both answer their row count, so a caller can tell a write
    ' that happened from one that found nothing to write.
    function rehash_credential( store, c )
        principal = c.principal
        kind = c.kind
        verifier = c.verifier
        version = c.version
        cost = _text(c, "cost")
        last_used = c.last_used
        r = store.exec(_rehash_credential)
        return r.rows_affected
    end function

    function touch_credential( store, principal, kind, last_used )
        r = store.exec(_touch_credential)
        return r.rows_affected
    end function

    ' Answers 1 when this presentation was the one that moved the counter and 0
    ' when another already had. The CALLER MUST READ IT: the row count is the
    ' whole of the atomicity, and a caller that ignored it would have written
    ' the slower idiom -- read, compare, write -- with a window between the read
    ' and the write that two processes fit through.
    function advance_counter( store, principal, kind, counter, last_used )
        r = store.exec(_advance_counter)
        return r.rows_affected
    end function

    ' Answers 1 when a credential of that kind was there to replace and 0 when
    ' there was none, so a caller can insert instead without having asked first.
    function replace_credential( store, c )
        principal = c.principal
        kind = c.kind
        verifier = c.verifier
        version = c.version
        cost = _text(c, "cost")
        created = c.created
        last_counter = 0
        if has(c, "last_counter") then
            if is_number(c.last_counter) then
                last_counter = c.last_counter
            end if
        end if
        key_version = _key_version_of(c)
        expires = _opt_instant(c, "expires")
        r = store.exec(_replace_credential)
        return r.rows_affected
    end function

    function delete_credential( store, principal, kind )
        r = store.exec(_delete_credential)
        return r.rows_affected
    end function

    ' ---- keys at rest --------------------------------------------------------
    function reseal_credential( store, principal, kind, verifier, key_version )
        r = store.exec(_reseal_credential)
        return r.rows_affected
    end function

    ' Every sealed credential still under a key version BELOW this one, which is
    ' what a rotation walks. Answers the sealed text and the version each row
    ' records, and nothing about the secret inside it.
    function sealed_credentials( store, below )
        out = []
        for each row in store.query(_sealed_credentials)
            append(out, { principal: row.principal, kind: row.kind,
                          verifier: row.verifier, key_version: row.key_version })
        next
        return out
    end function

    function count_sealed( store )
        rows = store.query(_count_sealed)
        if len(rows) = 0 then
            return 0
        end if
        return rows[0].n
    end function

    ' ---- recovery codes ------------------------------------------------------
    function put_recovery_code( store, c )
        id = c.id
        realm = c.realm
        principal = c.principal
        verifier = c.verifier
        version = c.version
        cost = _text(c, "cost")
        created = c.created
        store.exec(_put_recovery)
        return c.id
    end function

    ' THE UNSPENT ONES ONLY. A spent code is kept -- the row is the record that
    ' it was spent, and `consumed_at` is what a support question is answered
    ' from -- but it is never offered for verification again.
    function unspent_recovery_codes( store, realm, principal )
        out = []
        for each row in store.query(_unspent_recovery)
            append(out, { id: row.id, verifier: row.verifier,
                          version: row.version, cost: _absent(row.cost),
                          created: row.created })
        next
        return out
    end function

    ' 1 when this caller spent the code and 0 when another already had. The
    ' caller MUST read it: the row count is the whole of the atomicity, and a
    ' caller that ignored it would have written read-compare-write, which two
    ' processes fit a whole presentation through.
    function consume_recovery_code( store, id, at )
        r = store.exec(_consume_recovery)
        return r.rows_affected
    end function

    function clear_recovery_codes( store, realm, principal )
        r = store.exec(_clear_recovery)
        return r.rows_affected
    end function

    ' ---- notices -------------------------------------------------------------
    function append_notice( store, n )
        id = base64url_encode(random_bytes(16))
        realm = n.realm
        principal = n.principal
        kind = n.kind
        at = n.at
        detail = _text(n, "detail")
        store.exec(_append_notice)
        return id
    end function

    function notices_for( store, realm, principal )
        out = []
        for each row in store.query(_notices_for)
            append(out, { id: row.id, kind: row.kind, at: row.at,
                          detail: _absent(row.detail) })
        next
        return out
    end function

    ' A credential's key version, or `nothing` where the credential is not
    ' sealed at all -- a password verifier is not, and the column says which is
    ' which rather than leaving a zero to be interpreted.
    function _key_version_of( c )
        if not has(c, "key_version") then
            return nothing
        end if
        if not is_number(c.key_version) then
            return nothing
        end if
        if c.key_version <= 0 then
            return nothing
        end if
        return c.key_version
    end function

    ' ---- attempts ------------------------------------------------------------
    ' `ok` is stored as 1 or 0 and read back the same way: a boolean column
    ' would be a nicer promise than this driver can keep across stores.
    function record_attempt( store, a )
        id = a.id
        realm = a.realm
        account = a.account
        method = _text(a, "method")
        source = _text(a, "source")
        at = a.at
        ok = 0
        if a.ok then
            ok = 1
        end if
        store.exec(_record_attempt)
        return nothing
    end function

    function attempts_by_account( store, realm, account, method, since )
        return _attempts(store.query(_attempts_by_account))
    end function

    function attempts_by_source( store, realm, source, since )
        return _attempts(store.query(_attempts_by_source))
    end function

    ' The core counts over `at` as EPOCH SECONDS, because a rate window is
    ' arithmetic and `accounts` reads no clock; the column is a datetime so the
    ' rows stay legible to an operator reading the table by hand.
    function _attempts( rows )
        out = []
        for each row in rows
            append(out, { at: to_epoch(row.at), ok: row.ok = 1 })
        next
        return out
    end function

    function read_credential( store, principal, kind )
        rows = store.query(_read_credential)
        if len(rows) = 0 then
            return nothing
        end if
        return rows[0]
    end function

    ' ---- administrative grants -----------------------------------------------
    function put_admin_grant( store, g )
        id = g.id
        realm = g.realm
        application = g.application
        operation = g.operation
        granted_at = g.granted_at
        store.exec(_put_admin_grant)
        return g.id
    end function

    function admin_grants_for( store, realm, application )
        out = []
        for each row in store.query(_admin_grants_for)
            append(out, { id: row.id, operation: row.operation,
                          granted_at: row.granted_at })
        next
        return out
    end function

    function revoke_admin_grant( store, realm, application, operation, revoked_at )
        r = store.exec(_revoke_admin_grant)
        return r.rows_affected
    end function

    ' An optional instant: absent, `nothing` and `unknown` all mean "no deadline
    ' on this credential", which is what a password has and what an application
    ' credential must not (§8.1).
    function _opt_instant( r, field )
        if not has(r, field) then
            return nothing
        end if
        if is_unknown(r[field]) then
            return nothing
        end if
        return r[field]
    end function

    ' ---- organizations, membership and grants --------------------------------
    function put_organization( store, o )
        realm = o.realm
        id = o.id
        name = _text(o, "name")
        state = o.state
        created = o.created
        store.exec(_put_organization)
        return o.id
    end function

    function read_organization( store, realm, id )
        rows = store.query(_read_organization)
        if len(rows) = 0 then
            return nothing
        end if
        row = rows[0]
        return { realm: row.realm, id: row.id, name: _absent(row.name),
                 state: row.state, created: row.created }
    end function

    ' Answers 1 either way -- a membership restored and a membership created are
    ' both "this principal belongs to this tenant now", and a caller that had to
    ' tell them apart would be reading the primary key as a history.
    function add_member( store, m )
        realm = m.realm
        organization = m.organization
        principal = m.principal
        role = _text(m, "role")
        added_at = m.added_at
        back = store.exec(_restore_membership)
        if back.rows_affected = 1 then
            return 1
        end if
        store.exec(_put_membership)
        return 1
    end function

    function read_membership( store, realm, organization, principal )
        rows = store.query(_read_membership)
        if len(rows) = 0 then
            return nothing
        end if
        return { role: _absent(rows[0].role), added_at: rows[0].added_at }
    end function

    function remove_member( store, realm, organization, principal, removed_at )
        r = store.exec(_remove_membership)
        return r.rows_affected
    end function

    function members_of( store, realm, organization )
        out = []
        for each row in store.query(_members_of)
            append(out, { principal: row.principal, role: _absent(row.role),
                          added_at: row.added_at })
        next
        return out
    end function

    function put_grant( store, g )
        id = g.id
        realm = g.realm
        organization = g.organization
        principal = g.principal
        operation = g.operation
        resource = _text(g, "resource")
        granted_at = g.granted_at
        store.exec(_put_grant)
        return g.id
    end function

    function grants_for( store, realm, organization, principal )
        out = []
        for each row in store.query(_grants_for)
            append(out, { id: row.id, operation: row.operation,
                          resource: _text(row, "resource"),
                          granted_at: row.granted_at })
        next
        return out
    end function

    function revoke_grant( store, realm, organization, principal, operation, revoked_at )
        r = store.exec(_revoke_grant)
        return r.rows_affected
    end function

    ' ---- audit -----------------------------------------------------------------
    ' AND NEVER A SECRET (§5). What is written is the actor, the action, the
    ' subject and the outcome; a caller that puts a password in `detail` is
    ' writing it itself, which is why the core passes only what it composed.
    function append_audit( store, a )
        id = base64url_encode(random_bytes(16))
        actor = _text(a, "actor")
        action = a.action
        subject = _text(a, "subject")
        outcome = a.outcome
        at = a.at
        detail = _text(a, "detail")
        store.exec(_append_audit)
        return id
    end function

    ' ---- the pieces ---------------------------------------------------------
    ' IS THE SCHEMA ALREADY THERE? Asked of G-SQL's own catalog
    ' (`gsql.tables`), and the answer is NOT softened: a question this cannot
    ' answer is a real failure the caller must hear.
    '
    ' The first draft asked `select name from gsql_tables` -- a table G-SQL does
    ' not have -- inside `on error goto next`, and read the refusal as "no
    ' schema". So every open tried to create the schema again, and a store could
    ' be made but never REOPENED: a service restarting against its own database
    ' refused to start with "there is already a table realm". A catch that turns
    ' a wrong question into a plausible answer is worse than no catch, which is
    ' why there is none here. Found by §12's `configured` tier, which was the
    ' first thing to open the same store twice.
    function _has_schema( db )
        for each t in gsql.tables(db)
            if t.TABLE_NAME = "session" then
                return true
            end if
        next
        return false
    end function

    ' One absence out of this driver, whichever one the database used.
    function _absent( v )
        if is_unknown(v) then
            return nothing
        end if
        return v
    end function

    function _text( r, field )
        if not has(r, field) then
            return ""
        end if
        if is_nothing(r[field]) then
            return ""
        end if
        if is_unknown(r[field]) then
            return ""
        end if
        return r[field]
    end function

    function _flag( r, field )
        if not has(r, field) then
            return false
        end if
        if r[field] = true then
            return true
        end if
        return false
    end function

    function _opt_record( r, field )
        if not has(r, field) then
            return {}
        end if
        if not is_record(r[field]) then
            return {}
        end if
        return r[field]
    end function

end library
