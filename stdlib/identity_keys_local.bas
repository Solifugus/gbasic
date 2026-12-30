' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' identity_keys_local -- protected local key storage for G-Integrator
' (docs/identity_1_1_design.md §5, §22; Matthew's ruling of 2026-12-29).
'
' THE FIRST KEY PROVIDER, NOT THE INTERFACE. §5 says a TOTP secret is owed
' encryption at rest, "which is itself a key, with its own rotation", and this
' is where that key lives: in a file the authority owns, OUTSIDE the identity
' database, never in the repository and never in a log. An OS credential store,
' Azure Key Vault or an enterprise KMS is a SECOND LIBRARY with a `driver()` of
' its own and nothing else to change -- the same arrangement `identity_store_gsql`
' has, and for the same reason. Nothing in `identity`'s own API names a provider,
' so introducing one later changes no application's code.
'
' WHAT "PROTECTED" MEANS HERE, stated rather than implied, because a word like
' that can cover anything:
'
'   * the key file is 0600 in a 0700 directory, both set when it is created;
'   * a key file that anyone else can read is REFUSED rather than used, and the
'     mode is read from the filesystem, not remembered from when it was written;
'   * the directory is the authority's, outside the database directory, so a
'     backup of the database is not a backup of the keys and does not carry them;
'   * a key is never printed, returned to an application, or written anywhere
'     but this file.
'
' That is file-system protection and nothing more, which is exactly the point at
' which the next provider earns its place: a credential store or a KMS puts the
' key somewhere this process cannot read at rest and an operator cannot copy by
' accident. This provider does not pretend otherwise.
'
' A KEY IS NEVER SILENTLY REPLACED. `open` creates a first key only when it is
' told it may and the file is absent, and it SAYS SO (`created`), so the core can
' refuse to start when a key file has gone missing while encrypted credentials
' remain -- which is the one way a key provider can quietly destroy data. A key
' version a row needs and this file does not hold is refused by name, never
' minted.
'
' THE HANDLE IS THE PATH, and every read goes to the file. Two authorities over
' one store share one key file, so a rotation performed in one process must be
' visible in the other; caching the key material in a record would make that a
' question of which process rotated. A file read is microseconds against a
' 12 ms hash, so the arrangement costs nothing worth keeping.
library identity_keys_local

    ' The provider interface major. A core built against another refuses it by
    ' name, as it does a store driver's (§3).
    function interface_version()
        return 1
    end function

    ' The provider value, carrying its own driver table. `options` is
    ' `{ create: true|false }`; `create: false` refuses a key directory that is
    ' not there rather than making one, which is what a production deployment
    ' wants and what §22's `keys` tier measures.
    '
    ' Answers `created: true` only when this call minted the first key. The core
    ' reads that: a freshly minted key beside credentials that are already
    ' encrypted means the keys have been LOST, not that this is a new
    ' deployment, and starting would make every enrolled factor unreadable while
    ' looking like a successful start.
    function open( path, options )
        made = _ensure(path, options)
        return { kind: "local", interface: interface_version(),
                 handle: { path: path, file: _key_file(path) },
                 created: made, driver: driver() }
    end function

    ' The function table the core calls through, so the core never names this
    ' library. A second provider is a second library with a `driver()` of its
    ' own -- the arrangement, and the whole reason this file exists separately.
    function driver()
        return { kind: "local", interface: interface_version(),
                 current: current, key_of: key_of, versions: versions,
                 rotate: rotate, export_keys: export_keys,
                 import_keys: import_keys, protection: protection,
                 close: close }
    end function

    ' The key to seal WITH: `{ version, key }`, the key 32 raw bytes for
    ' AES-256-GCM. Read from the file on every call, so a rotation in another
    ' process is seen here.
    function current( handle )
        held = _read(handle)
        v = held.current
        return { version: v, key: _material(held, v) }
    end function

    ' The key a sealed secret needs, BY VERSION. REFUSED BY NAME when this file
    ' does not hold it -- never minted, never substituted. A caller that got a
    ' fresh key here would be handed something that decrypts nothing, and the
    ' failure would surface as "that secret is corrupt" rather than as "the key
    ' for version 3 is not here", which is the difference between an operator
    ' restoring a backup and an operator re-enrolling every factor.
    function key_of( handle, version )
        held = _read(handle)
        return _material(held, version)
    end function

    ' Every version this file holds, in order. What a rotation's "and the old
    ' ones are still here" is checked against.
    function versions( handle )
        held = _read(handle)
        out = []
        for each k in keys(held.keys)
            append(out, number(k))
        next
        return sort(out)
    end function

    ' A NEW CURRENT VERSION, the old ones KEPT. Rotation is two halves and this
    ' is only the first: the second is re-sealing what the old key protects,
    ' which the authority does because only it can reach the credentials. An
    ' old key must stay until nothing needs it, or rotation would be deletion.
    function rotate( handle )
        held = _read(handle)
        v = 0
        for each k in keys(held.keys)
            if number(k) > v then
                v = number(k)
            end if
        next
        v = v + 1
        held.keys[string(v)] = base64url_encode(random_bytes(32))
        held.current = v
        _write(handle, held)
        return v
    end function

    ' THE BACKUP. What comes back IS the key material -- every version of it --
    ' so it is handled as the secret it is: written somewhere a database backup
    ' is not, never logged, never sent to an application. The authority does not
    ' expose this through any verb; an operator calls it, or copies the file,
    ' which is the same bytes.
    function export_keys( handle )
        return read({file}handle.file)
    end function

    ' THE RESTORE. Refuses to write over a key file that is already there unless
    ' told `replace: true`, because restoring onto live keys is how a restore
    ' destroys what it was meant to protect. The bundle is validated before
    ' anything is written.
    function import_keys( handle, bundle, options )
        replace = false
        if is_record(options) then
            if has(options, "replace") then
                replace = options.replace
            end if
        end if
        if exists({file}handle.file) and not replace then
            _refuse("KEYS_PRESENT", "identity_keys_local: a key file is already at " + handle.file + "; restoring over live keys needs `{ replace: true }`, and the live file should be copied aside first")
        end if
        held = _parse(bundle, "the bundle")
        _ensure_dir(handle.path)
        _write(handle, held)
        return len(keys(held.keys))
    end function

    ' Nothing is held open, so there is nothing to close; the verb exists
    ' because the driver contract has one and a provider that DID hold
    ' something must be reachable the same way.
    function close( handle )
        return nothing
    end function

    ' WHAT PROTECTS THE KEY FILE ON THIS PLATFORM, and what this library can
    ' CHECK about it -- which are not the same question, and saying so is the
    ' point of this function existing at all.
    '
    ' POSIX: the MODE, 0600 in a 0700 directory, read from the filesystem on
    ' every read. A key file others can read is refused rather than used.
    '
    ' WINDOWS: a protected OWNER-ONLY DACL, applied AT CREATION by the runtime
    ' (`temp_file` goes through src/platform_win32.c's `owner_only_attributes`,
    ' and `atomic_replace` re-links that same file), so there is no moment at
    ' which the key file exists under the parent folder's inherited ACL -- which
    ' is the window a `chmod` afterwards would leave. That mechanism exists
    ' because of exactly this hazard, measured on Windows 2026-10-17: with
    ' %TEMP% pointed at a shared folder, a temp file holding a secret was
    ' readable and modifiable by INTERACTIVE, SERVICE and BATCH while
    ' `permissions` reported 0666.
    '
    ' AND THAT LAST CLAUSE IS WHY THE MODE IS NOT CHECKED THERE. Windows
    ' synthesises `mode` from the read-only attribute alone -- 0666, or 0444
    ' when it is set -- so a mode check would refuse every correctly protected
    ' key file on the platform; and `chmod` expresses only the owner write bit
    ' there and warns (2114) saying so, which would be a warning per key write
    ' about something the platform cannot do. Nothing in gBASIC's API reads an
    ' ACL back, so this library NAMES WHAT IT CANNOT VERIFY rather than implying
    ' it verified it -- the same honesty `socketmode` keeps about peer identity
    ' on Windows, where a pid is what the platform gives and is logged and never
    ' trusted.
    function protection( handle )
        if platform() = "windows" then
            return { mechanism: "dacl", checked: false,
                     note: "an owner-only DACL applied at creation, blocking inheritance from the parent folder; gBASIC cannot read an ACL back, so it is not re-checked on each read" }
        end if
        return { mechanism: "mode", checked: true,
                 note: "0600 in a 0700 directory, read from the filesystem on every read" }
    end function

    ' ---- the file ------------------------------------------------------------
    function _key_file( path )
        return join_path(path, "keys.json")
    end function

    ' Makes the directory and the first key when told it may, and answers
    ' whether it minted one. The modes are set HERE, at creation, and checked
    ' again on every read, since a mode set once is not a mode that stayed.
    function _ensure( path, options )
        create = false
        if is_record(options) then
            if has(options, "create") then
                create = options.create
            end if
        end if
        file = _key_file(path)
        if exists({file}file) then
            return false
        end if
        if not create then
            _refuse("NO_KEYS", "identity_keys_local: there is no key file at " + file + ", and this provider was not told it may create one; restore the backup rather than starting without it")
        end if
        _ensure_dir(path)
        held = { format: 1, current: 1,
                 keys: { "1": base64url_encode(random_bytes(32)) } }
        _write({ path: path, file: file }, held)
        return true
    end function

    function _ensure_dir( path )
        if not exists({file}path) then
            ignored = make_dir(path, { parents: true })
        end if
        ignored = _harden(path, "0700")
        return nothing
    end function

    ' The mode is set where a mode is the control and LEFT ALONE where it is
    ' not: on Windows `chmod` can express only the owner write bit and warns
    ' (2114) saying so, so calling it would trade a warning per key write for
    ' nothing, while the protection there is the DACL the runtime applies at
    ' creation (see `protection`).
    function _harden( path, mode )
        if platform() = "windows" then
            return nothing
        end if
        return chmod({file}path, mode)
    end function

    ' WRITTEN THROUGH A TEMPORARY FILE IN THE SAME DIRECTORY, so a key file is
    ' never half-written: a rotation interrupted part way must leave either
    ' every old version or every old version plus the new one. `atomic_replace`
    ' is one `rename(2)`, and it refuses across filesystems rather than
    ' degrading to copy+delete, which is why the temporary is made HERE.
    function _write( handle, held )
        _ensure_dir(handle.path)
        ' THE TEMPORARY IS MADE IN THE KEY DIRECTORY, and that placement is the
        ' Windows protection as well as the same-filesystem requirement:
        ' `temp_file` creates with an owner-only DACL there, and the replace
        ' re-links that same file, so the key file is never visible under the
        ' folder's inherited ACL.
        temp = temp_file({ in: handle.path })
        ignored = write(temp, json_encode(held))
        ignored = _harden(temp, "0600")
        ignored = atomic_replace(temp, {file}handle.file)
        ignored = _harden(handle.file, "0600")
        return nothing
    end function

    ' THE MODE IS READ FROM THE FILESYSTEM. A key file anyone else can read is
    ' refused rather than used: the protection this provider offers IS the mode,
    ' so using the file while the mode is wrong would be offering nothing while
    ' saying otherwise. Refused and not repaired, because a key that has been
    ' world-readable has to be assumed read.
    function _read( handle )
        if not exists({file}handle.file) then
            _refuse("NO_KEYS", "identity_keys_local: the key file at " + handle.file + " is gone; it is not regenerated, because a new key would leave every enrolled factor unreadable while looking like a working start")
        end if
        if protection(handle).checked then
            p = permissions({file}handle.file)
            if not _owner_only(p.mode) then
                _refuse("KEYS_EXPOSED", "identity_keys_local: the key file at " + handle.file + " has mode " + string(p.mode) + "; a key other accounts can read is assumed read, so it is refused rather than used -- rotate it, and set 0600")
            end if
        end if
        return _parse(read({file}handle.file), handle.file)
    end function

    ' The last two octal digits are the group's and everyone else's. Nothing is
    ' assumed about the first: a setuid bit on a data file is somebody else's
    ' problem and not a reason to refuse a key.
    function _owner_only( mode )
        if not is_string(mode) then
            return false
        end if
        n = len(mode)
        if n < 2 then
            return false
        end if
        return right(mode, 2) = "00"
    end function

    function _parse( text, what )
        held = json_decode(text)
        if not is_record(held) then
            _refuse("KEYS_UNREADABLE", "identity_keys_local: " + what + " is not a key file; nothing was written over it")
        end if
        if not has(held, "keys") or not has(held, "current") then
            _refuse("KEYS_UNREADABLE", "identity_keys_local: " + what + " holds no `keys` and `current`; nothing was written over it")
        end if
        if not is_record(held.keys) then
            _refuse("KEYS_UNREADABLE", "identity_keys_local: " + what + "'s `keys` is " + type(held.keys) + ", not a record of version to key")
        end if
        return held
    end function

    ' A version's raw bytes, refused by name where the file does not hold it.
    function _material( held, version )
        k = string(version)
        if not has(held.keys, k) then
            _refuse("NO_KEY", "identity_keys_local: no key of version " + k + " is held here; versions " + join(_version_text(held), ", ") + " are. A secret sealed under a key that is gone needs the backup, not a new key")
        end if
        raw = base64url_decode(held.keys[k])
        if byte_count(raw) != 32 then
            _refuse("KEYS_UNREADABLE", "identity_keys_local: the key of version " + k + " is " + string(byte_count(raw)) + " bytes, and AES-256 takes 32")
        end if
        return raw
    end function

    function _version_text( held )
        out = []
        for each k in keys(held.keys)
            append(out, k)
        next
        return sort(out)
    end function

    ' A text `code` on a structured raise is silently dropped by this runtime,
    ' so the named code travels as `error.details.failure` -- what every other
    ' library here does (§11).
    function _refuse( failure, message )
        error { message: message, source: "identity_keys_local", failure: failure }
    end function

end library
