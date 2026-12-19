#!/usr/bin/env bash
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -euo pipefail

cd "$(dirname "$0")/.."

# edgar negative tests create a throwaway sqlite cache before raising; clean it.
cleanup_negative_artifacts() {
    rm -f examples/tmp_edgar_neg_identity.db examples/tmp_edgar_neg_miss.db examples/tmp_edgar_neg_doc.db examples/tmp_xml_uac.xml examples/tmp_xml_deep.xml examples/tmp_xml_sub.xml
}
trap cleanup_negative_artifacts EXIT

cases=(
    negative_append_type
    negative_insert_type
    negative_insert_bounds
    negative_remove_bounds
    negative_insert_fractional
    negative_take_first_type
    negative_take_first_empty
    negative_take_last_empty
    negative_reverse_type
    negative_unique_type
    negative_encode_typed
    negative_compare_array_order
    negative_compare_record_order
    negative_compare_array_scalar_order
    negative_compare_record_scalar_order
    negative_sort_type
    negative_sort_mixed
    negative_sort_nested_array
    negative_mod_zero
    negative_mod_type
    negative_mod_arity
    negative_concat_type
    negative_merge_type
    negative_add_bool
    negative_add_nothing
    negative_index_nothing
    negative_block_head_sub
    negative_builtin_as_value
    negative_args_outside_main
    negative_money_modifier
    negative_try_block
    negative_try_catch
    negative_block_head_foo
    negative_index_unknown
    negative_add_array
    negative_add_record
    negative_type_builtin_arity
    negative_user_function_arity
    negative_has_builtin_dotted
    negative_string_arithmetic
    negative_unary_string_arithmetic
    negative_unterminated_string
    negative_multiline_unterminated_string
    negative_multiline_string_line_tracking
    negative_datetime_string_comparison
    negative_now_arity
    negative_now_too_many
    negative_now_unknown_zone
    negative_exit_range
    negative_epoch_type
    negative_qualified_missing_function
    negative_unknown_order
    negative_env_arity
    negative_env_type
    negative_sleep_arity
    negative_sleep_type
    negative_renamed_count
    negative_renamed_remove_tree
    negative_renamed_list_files
    negative_renamed_mtime
    negative_renamed_ui_caret
    negative_renamed_ui_event
    negative_ui_show_option
    negative_modifier_is_function
    negative_sleep_negative
    negative_edgar_unset_identify
    negative_edgar_offline_miss
    negative_edgar_document_miss
    negative_xml_not_loaded
    negative_xml_malformed
    negative_xml_parse_arity
    negative_xml_parse_type
    negative_xml_parse_html_arity
    negative_xml_parse_html_type
    negative_xml_find_arity
    negative_xml_find_path_type
    negative_xml_attr_arity
    negative_xml_parse_option
    negative_xml_encode_arity
    negative_xml_encode_malformed
    negative_xml_read_type
    negative_xml_read_closed
    negative_xml_reader_missing
    negative_xml_reader_depth
    negative_xml_subtree_non_element
    negative_xml_subtree_closed
    negative_xml_skip_to_type
    negative_xml_skip_to_closed
    negative_ownership_stake_unstructured
    negative_llm_retry_exhausted
    negative_llm_offline_miss
    negative_llm_tool_loop_limit
    negative_llm_tool_duplicate
    negative_llm_tool_not_callable
    negative_json_strict_unknown
    negative_json_strict_nonfinite
    negative_json_strict_live
    negative_reflect_unknown_var
    negative_reflect_count_scalar
    negative_reflect_unknown_field
    negative_reflect_element_oor
    negative_reflect_bad_function
    negative_chained_lvalue
    negative_chained_not_callable
    negative_chained_method_missing
    negative_password_hash_arity
    negative_password_hash_type
    negative_password_verify_arity
    negative_password_verify_password_type
    negative_password_verify_hash_type
    negative_secure_token_arity
    negative_secure_token_type
    negative_secure_token_fractional
    negative_secure_token_zero
    negative_secure_token_large
    negative_sqlite_not_loaded
    negative_odbc_not_loaded
    negative_pg_not_loaded
    negative_pg_connect_type
    negative_pg_connect_field
    negative_pg_connect_dbname
    negative_pg_close_arity
    negative_pg_close_type
    negative_pg_query_arity
    negative_pg_query_connection
    negative_pg_exec_arity
    negative_pg_begin_arity
    negative_pg_commit_arity
    negative_pg_rollback_arity
    negative_pg_transaction_type
    negative_webclient_get_url_type
    negative_webclient_post_url_type
    negative_webclient_post_body_type
    negative_webclient_request_type
    negative_webclient_request_missing_url
    negative_webclient_request_method_type
    negative_webclient_request_headers_type
    negative_webclient_request_header_value
    negative_webclient_request_body_type
    negative_webclient_malformed_url
    negative_round_record
    negative_round_array
    negative_round_string
    negative_round_places
    negative_round_arity
    negative_round_arity3
    negative_next_name_mismatch
    negative_until_as_name
    negative_do_loop_until
    negative_break_unknown_loop
    negative_continue_unknown_loop
    negative_default_arity
    negative_real_path_arity
    negative_real_path_nul
    negative_file_type_arity
    negative_file_type_type
    negative_webserver_listen_port
    negative_webserver_listen_arity
    negative_webserver_listen_options_type
    negative_webserver_listen_option_unknown
    negative_webserver_listen_address_type
    negative_webserver_listen_address_invalid
    negative_webserver_response_missing_id
    negative_webserver_response_body_type
    negative_webserver_response_headers_type
    negative_webserver_response_header_value
    negative_webserver_response_cookies_type
    negative_webserver_response_cookie_value
    negative_webserver_response_cookie_newline
    negative_webserver_redirect_arity
    negative_webserver_redirect_request_type
    negative_webserver_redirect_request_id
    negative_webserver_redirect_location_type
    negative_webserver_redirect_location_invalid
    negative_webserver_redirect_status
    negative_find_type
    negative_function_assignment
    negative_function_compare_order
    negative_this_outside_method
    negative_this_read_only
    negative_method_attach_non_record
    negative_constructor_params
    negative_len_assignment
    negative_foo_assignment
    negative_getname_assignment
    negative_call_lvalue_index
    negative_call_lvalue_field
    negative_call_lvalue_dynamic_index
    negative_temporary_lvalue
    negative_malformed_lvalue
    negative_array_string_key
    negative_record_numeric_key
    negative_noncontainer_dynamic_lookup
    negative_consider_missing_end
    negative_consider_else_before_if
    negative_consider_duplicate_else
    negative_consider_malformed
    negative_inline_if_block_else_missing_end
    negative_inline_if_compound_statement
    negative_while_missing_end
    negative_break_outside_loop
    negative_continue_outside_loop
    negative_goto_top_level
    negative_gosub_top_level
    negative_for_each_number
    negative_for_each_record
    negative_file_size_arity
    negative_file_size_type
    negative_file_size_directory
    negative_file_size_missing
    negative_file_mtime_arity
    negative_file_mtime_type
    negative_file_mtime_missing
    negative_atomic_replace_arity
    negative_atomic_replace_type
    negative_atomic_replace_missing
    negative_file_delete_type
    negative_file_copy_type
    negative_file_move_type
    negative_file_list_type
    negative_file_copy_missing
    negative_file_move_missing
    negative_file_copy_target
    negative_file_move_target
    negative_make_dir_type
    negative_remove_dir_type
    negative_remove_dir_missing
    negative_remove_dir_nonempty
    negative_make_dir_exists
    negative_overwrite_file_type
    negative_overwrite_text_type
    negative_overwrite_negative_position
    negative_overwrite_fractional_position
    negative_overwrite_beyond_eof
    negative_overwrite_missing
    negative_path_join_type
    negative_path_unary_type
    negative_path_join_missing
    negative_path_unary_missing
    negative_path_join_too_many
    negative_path_unary_too_many
    negative_read_directory
    negative_read_at_arity
    negative_read_at_type
    negative_read_at_negative
    negative_read_at_fractional
    negative_remove_tree_file
    negative_temp_file_option
    negative_temp_file_prefix_path
    negative_temp_file_bare
    negative_chmod_number
    negative_set_mtime_number
    negative_stem_arity
    negative_stem_type
    negative_path_split_nul
    negative_join_path_nul_right
    negative_read_lines_type
    negative_read_lines_missing
    negative_read_lines_no_arguments
    negative_read_lines_too_many
    negative_left_type
    negative_mid_arity
    negative_trim_type
    negative_split_empty_separator
    negative_join_type
    negative_join_element_type
    negative_modifier_split_empty
    negative_modifier_join_element_type
    negative_lowered_modifier_type
    negative_uppered_modifier_type
    negative_number_modifier_invalid
    negative_number_time_only
    negative_bitwise_noninteger
    negative_bitwise_range
    negative_bitwise_negative
    negative_bitwise_shift_count
    negative_bitwise_arity
    negative_decode_malformed
    negative_quote_record
    negative_watcher_cycle
    negative_chr_arity
    negative_chr_type
    negative_chr_range
    negative_chr_surrogate
    negative_chr_fractional
    negative_code_arity
    negative_code_type
    negative_code_empty
    negative_uesc_surrogate
    negative_uesc_range
    negative_uesc_zero
    negative_deserialize_type
    negative_deserialize_garbage
    negative_serialize_arity
    negative_send_non_actor
    negative_self_args
    negative_send_arity
    negative_send_strict_link
    negative_send_strict_type
    negative_spawn_unknown
    negative_spawn_arity
    negative_receive_arity
    negative_receive_timeout_type
    negative_pbi_unknown_policy
    negative_pbi_reset_missing_value
    negative_pbi_value_on_nonreset
    negative_pbi_new_non_record
    negative_seed_arity
    negative_seed_type
    negative_random_arity
    negative_random_int_arity
    negative_random_int_order
    negative_random_int_fractional
    # Rebaselined + wired in D0.5 (previously orphaned with the retired 3-line
    # "Error code: N" format; re-captured to the current single-line format).
    negative_count_nothing
    negative_count_unknown
    negative_count_number
    negative_count_boolean_true
    negative_count_boolean_false
    negative_count_arity_zero
    negative_count_arity_two
    negative_repeat_type
    negative_repeat_negative
    negative_repeat_fractional
    negative_replace_type
    negative_replace_empty_search
    negative_starts_with_type
    negative_ends_with_type
    negative_has_key_type
    negative_has_record_type
    negative_keys_type
    negative_values_type
    negative_remove_key_record_type
    negative_remove_key_key_type
    negative_number_conversion
    negative_boolean_conversion
    negative_array_conversion
    negative_record_conversion
    negative_print_to_missing_expr
    negative_print_to_unknown_stream
    negative_try_decode_arity
    negative_monotonic_arity
    negative_modifier_escape_surrogate
    negative_modifier_escape_nul
    negative_clause_stmt_start
    negative_try_decode_type
    negative_library_error_path
    negative_load_native
    negative_for_step_zero
    negative_for_bound_type
    negative_duration_order_months
    negative_duration_scale_fraction
    negative_duration_literal_months
    negative_duration_literal_seconds
    negative_duration_literal_year
    negative_duration_div_zero
    negative_duration_total_months
    negative_datetime_bad_field
    negative_duration_bad_field
    negative_dates_no_business
    negative_dates_select_no_nth
    negative_dates_series_zero
    negative_dates_select_unknown_field
    negative_dates_series_when_unknown_field
    negative_dates_calendar_unknown_field
    negative_schedule_no_hours
    negative_zone_unknown
    negative_zone_allday
    negative_dates_hours_months
    negative_dates_hours_nohours
    negative_dates_observe_bad
    negative_money_dollar
    negative_unwatch_nonwatcher
    negative_watch_named_scope
    negative_encode_watcher
    negative_watcher_ordering
    negative_send_watcher
    negative_chart_y_text
    negative_chart_palette_overflow
    negative_chart_unequal_columns
    negative_chart_no_column
    negative_chart_dup_category
    negative_chart_stacked_negative
    negative_chart_hist_text
    negative_chart_pie_unknown
    negative_chart_pie_negative
    negative_chart_heatmap_ragged
    negative_duplicate_function
    negative_duplicate_function_program
    negative_duplicate_function_library
    negative_unqualified_library_call
    negative_unqualified_ambiguous
    negative_alias_native_target
    negative_alias_native_name
    negative_alias_native_own_name
    negative_alias_duplicate
    negative_alias_shadows_library
    negative_alias_shadowed_by_library
    negative_alias_same_declared_name
    negative_alias_declared_name_gone
    negative_qt_renamed_ui
    negative_library_not_loaded
    negative_library_lacks_function
    negative_number_of_money
    negative_wend
    negative_endwhile
    negative_do_loop
    negative_escaped_quote
    negative_escaped_quote_line
    negative_escaped_quote_meant
)

for name in "${cases[@]}"; do
    source="tests/$name.bas"
    expected="tests/$name.err"
    stdout_file="$(mktemp)"
    stderr_file="$(mktemp)"

    if ./gbasic "$source" >"$stdout_file" 2>"$stderr_file"; then
        printf 'FAIL %s\n' "$source"
        printf 'expected nonzero exit\n'
        rm -f "$stdout_file" "$stderr_file"
        exit 1
    fi

    actual_text="$(cat "$stderr_file")"
    expected_text="$(cat "$expected")"

    # A few goldens pin a message that libxml2 WROTE, not one we wrote, and
    # libxml2 rewords its diagnostics between releases. negative_xml_reader_depth
    # is the example: 2.15.2 says "Excessive depth in document: 256, use
    # XML_PARSE_HUGE option ... column 774" and 2.9.14 (Ubuntu 24.04 LTS, and the
    # riscv64 VM) drops the comma and reports column 777. Unlike
    # negative_xml_malformed -- fixed by choosing an input whose message is
    # stable -- there is no wording here that both versions produce, because the
    # COLUMN differs too.
    #
    # So such a case declares the libxml2 it was captured against in a sidecar
    # `tests/NAME.libxml2min`, and is skipped on anything older. A sidecar rather
    # than a name hardcoded in this runner: the requirement then lives next to
    # the golden it constrains, and shows up when someone looks at the case.
    minfile="tests/$name.libxml2min"
    if [ -f "$minfile" ] && command -v pkg-config >/dev/null 2>&1; then
        have="$(pkg-config --modversion libxml-2.0 2>/dev/null || echo "")"
        want="$(tr -d '[:space:]' <"$minfile")"
        if [ -n "$have" ] && [ "$have" != "$want" ] &&
           [ "$(printf '%s\n%s\n' "$have" "$want" | sort -V | head -1)" = "$have" ]; then
            printf 'SKIP %s (golden pins libxml2 %s wording; this build has %s)\n' \
                   "$source" "$want" "$have"
            rm -f "$stdout_file" "$stderr_file"
            continue
        fi
    fi
    # Same optional-dependency rule as run_examples.sh: when a module is compiled
    # out, its negative cases raise the build's "not available" error instead of
    # the specific misuse they pin, which is correct behaviour and not a failure.
    # Only skip when the EXPECTED text is not itself that message -- negative_
    # xml_not_loaded and friends deliberately assert an unavailable module, and
    # must still be compared rather than skipped past.
    # A PLATFORM refusal is the same kind of answer -- `webserver.listen is not
    # available on Windows yet` reaches a listen misuse before the misuse can be
    # judged -- and is treated the same way, under the same two conditions.
    if [[ "$actual_text" != "$expected_text" ]] &&
       grep -qE 'support is (not available in this build|unavailable)|not available on Windows' "$stderr_file" &&
       ! grep -qE 'support is (not available in this build|unavailable)|not available on Windows' "$expected"; then
        printf 'SKIP %s (module compiled out, or refused on this platform)\n' "$source"
        rm -f "$stdout_file" "$stderr_file"
        continue
    fi
    # A case may declare, in a sidecar `tests/NAME.nolineno`, that the LINE and
    # COLUMN of a raise inside a stdlib library are not part of what it pins.
    # Both sides are then normalised to `stdlib/<lib>.bas:LINE:COL`.
    #
    # WHY. `stdlib/llm.bas` gained a canonical transcript, keyed replay and
    # embeddings in one day, and each insertion moved every line below it: five
    # goldens rebaselined THREE TIMES for a change none of them was about. The
    # line number asserts nothing here -- all five messages are distinct, so it
    # identifies nothing the text does not -- and this is the trade
    # run_web_routes.sh already made in as many words: "the text is the
    # contract". The FILE is still pinned, so a raise moving to another library
    # still fails; only the digits are let go.
    #
    # NOT a blanket rule: run_chart.sh deliberately pins chart's line numbers,
    # because a plausible wrong picture is worse than an error and the position
    # is how you tell which of several similar refusals fired.
    if [ -f "tests/$name.nolineno" ]; then
        norm='s|\(stdlib/[a-z_]*\.bas\):[0-9][0-9]*:[0-9][0-9]*|\1:LINE:COL|g'
        actual_text="$(printf '%s' "$actual_text" | sed "$norm")"
        expected_text="$(printf '%s' "$expected_text" | sed "$norm")"
    fi
    if [[ "$actual_text" == "$expected_text" ]]; then
        printf 'PASS %s\n' "$source"
    else
        printf 'FAIL %s\n' "$source"
        actual_norm="$(mktemp)"
        expected_norm="$(mktemp)"
        printf '%s\n' "$actual_text" >"$actual_norm"
        printf '%s\n' "$expected_text" >"$expected_norm"
        diff -u "$expected_norm" "$actual_norm" || true
        rm -f "$actual_norm" "$expected_norm" "$stdout_file" "$stderr_file"
        exit 1
    fi

    if [[ -s "$stdout_file" ]]; then
        printf 'FAIL %s\n' "$source"
        printf 'expected empty stdout\n'
        cat "$stdout_file"
        rm -f "$stdout_file" "$stderr_file"
        exit 1
    fi

    rm -f "$stdout_file" "$stderr_file"
done

# --- A RESERVED WORD USED AS A NAME SAYS WHICH WORD (DOGFOOD 43) -----------
#
# `on = 0` reported `unexpected OP_EQ, expecting IDENT or ERROR_VALUE`: the
# position was right and the message was about the `=`, the one token on that
# line that is NOT the problem, while nothing said `on` is reserved. Both cases
# in the report were real and both were ordinary English words a beginner
# reaches for.
#
# THREE SHAPES, and they are deliberately narrow -- a note that fired on every
# syntax error near a keyword would be wrong more often than right, and a
# diagnostic that is sometimes a lie is worse than a terse one. The CONTROLS
# below outnumber the positives for that reason.
rw_work="$(mktemp -d)"
rw_fail=0
rw_says() {   # source line, expected word
    printf 'program main()\n%s\nend program\n' "$1" > "$rw_work/r.bas"
    local got; got="$(./gbasic "$rw_work/r.bas" 2>&1 >/dev/null || true)"
    case "$got" in
        *"'$2' is a reserved word and cannot be used as a name"*)
            printf 'PASS reserved word named: %s\n' "$1" ;;
        *) printf 'FAIL reserved word not named: %s\n       %s\n' "$1" "$got"; rw_fail=1 ;;
    esac
}
rw_silent() {   # source line -- an ordinary syntax error, no note
    printf 'program main()\n%s\nend program\n' "$1" > "$rw_work/r.bas"
    local got; got="$(./gbasic "$rw_work/r.bas" 2>&1 >/dev/null || true)"
    case "$got" in
        *"is a reserved word"*)
            printf 'FAIL a note fired on an ordinary error: %s\n       %s\n' "$1" "$got"; rw_fail=1 ;;
        *) printf 'PASS no note: %s\n' "$1" ;;
    esac
}
# statement-initial (bison offers NO expected list here, which is why this
# shape needed a rule of its own)
rw_says 'each = 5'  each
rw_says 'to = 1'    to
rw_says 'step = 3'  step
# the assignment shape, where the unexpected token is the `=` and the reserved
# word is the one before it
rw_says 'on = 0'    on
# and where the reserved word IS the unexpected token and an identifier was
# what the grammar wanted
printf 'function f(label, each)\n  return 1\nend function\n' > "$rw_work/r2.bas"
case "$(./gbasic "$rw_work/r2.bas" 2>&1 >/dev/null || true)" in
    *"'each' is a reserved word"*) printf 'PASS reserved word named: a parameter list\n' ;;
    *) printf 'FAIL reserved word not named in a parameter list\n'; rw_fail=1 ;;
esac
# THE CONTROLS, and MEASURED rather than assumed -- the first draft of this
# comment credited the wrong one. Each rule has a different over-correction and
# a different control catches it:
#   `for i = 1 to`  -- generalise the ASSIGNMENT rule to "the previous token
#                      was a keyword" and the note fires here, where `to` is
#                      perfectly correct and nobody tried to name anything.
#   `then x = 1`    -- drop the `=` requirement from the STATEMENT-START rule
#                      and the note fires here, on a misplaced keyword the
#                      author never tried to use as a name. (Proven red; the
#                      pre-existing negative_do_loop_until golden catches the
#                      same perturbation, which is honest overlap.)
#   `x = = 2`       -- the unexpected token is `=` and so is the one before it.
#   `next`          -- a keyword statement that is simply incomplete.
rw_silent 'for i = 1 to'
rw_silent 'then x = 1'
rw_silent 'x = = 2'
rw_silent 'next'
rm -rf "$rw_work"

# --- A BAD BLOCK HEAD IS NAMED WHERE IT IS WRITTEN (DOGFOOD 31) ------------
# The two goldens above pin the message. These pin the three things a golden
# cannot: that the head OUTRANKS the body error, that a parsable bad head is
# still left to the load-time checker (which reports better, being a checker),
# and that an ordinary syntax error is not hijacked by either.
bh_work="$(mktemp -d)"
bh_fail=0
bh() { printf '%s\n' "$1" > "$bh_work/b.bas"; ./gbasic "$bh_work/b.bas" 2>&1 >/dev/null || true; }
# 1. the body is what fails, the HEAD is what is reported -- and at line 1.
got="$(bh 'sub greet()
  print "hi"
end sub')"
case "$got" in
    *":1:1: unknown declarative block 'sub'"*) printf 'PASS block head named at its own line\n' ;;
    *) printf 'FAIL block head not named at its own line\n       %s\n' "$got"; bh_fail=1 ;;
esac
# 2. THE CONTROL THAT KEEPS THE PARSER OUT OF THE CHECKER'S WAY: a head whose
#    body PARSES must still be left to the load-time pass, which can name
#    several problems in one file where the parser stops at the first. Without
#    this, "report the head early" quietly costs every other head diagnostic.
got="$(bh 'observer o( port: 1 )
end observer')"
case "$got" in
    *"unknown declarative block 'observer'"*) printf 'PASS a parsable bad head still reaches the checker\n' ;;
    *) printf 'FAIL a parsable bad head did not reach the checker\n       %s\n' "$got"; bh_fail=1 ;;
esac
# 3. AND AN ORDINARY SYNTAX ERROR IS NOT HIJACKED, or "name the head" would be
#    satisfied by naming it for everything.
got="$(bh 'x = = 2')"
case "$got" in
    *"unknown declarative block"*) printf 'FAIL an ordinary syntax error was hijacked\n       %s\n' "$got"; bh_fail=1 ;;
    *) printf 'PASS an ordinary syntax error is untouched\n' ;;
esac
# 4. THE STALE-NOTE CONTROL, and it was MISSING until a perturbation failed to
#    go red: the note has to be dropped when the block reduces, or it sits
#    there and hijacks the NEXT syntax error in the file. Measured -- without
#    the clear, `x = = 2` two lines below a perfectly parsable `observer`
#    block is reported as "unknown declarative block 'observer'" at line 1,
#    which is the reports-the-wrong-cause shape this whole cluster was about,
#    reintroduced by the fix for it. None of the checks above can see this:
#    they each have only one defect in the file.
got="$(bh 'observer o( port: 1 )
end observer
x = = 2')"
case "$got" in
    *"unknown declarative block"*)
        printf 'FAIL a stale block note hijacked a later error\n       %s\n' "$got"; bh_fail=1 ;;
    *) printf 'PASS a later error is not blamed on an earlier block\n' ;;
esac

# 5. AND A REAL SERVER BLOCK IS UNTOUCHED. GBASIC_PATH because a server block
#    implies `load web`, which must resolve against THIS tree's stdlib -- without
#    it this control passed only where the caller's environment happened to set
#    one, and failed with "library not found: web" everywhere else.
if GBASIC_PATH=stdlib ./gbasic tests/web_server_block/block_hoist.bas >/dev/null 2>&1; then
    printf 'PASS a real server block still parses and runs\n'
else
    printf 'FAIL a real server block broke\n'; bh_fail=1
fi
rm -rf "$bh_work"

# --- A BUILTIN IS NOT AN UNDEFINED VARIABLE --------------------------------
# The golden above pins the message. This is the CONTROL that keeps it from
# being "call everything a builtin": a name the language does not know must
# still get the plain `undefined variable`, and a VARIABLE that shadows a
# builtin must still resolve -- the message is reached only after the whole
# environment walk has failed, so nothing about resolution changed.
bv_work="$(mktemp -d)"
bv_fail=0
bv() { printf '%s\n' "$1" > "$bv_work/b.bas"; ./gbasic "$bv_work/b.bas" 2>&1 >/dev/null || true; }
case "$(bv 'print no_such_name_at_all')" in
    *"undefined variable: no_such_name_at_all"*) printf 'PASS an unknown name is still undefined\n' ;;
    *) printf 'FAIL an unknown name lost its message\n'; bv_fail=1 ;;
esac
out="$(printf 'len = 5\nprint len\n' > "$bv_work/b.bas"; ./gbasic "$bv_work/b.bas" 2>&1)"
case "$out" in
    5*) printf 'PASS a variable shadowing a builtin still resolves\n' ;;
    *) printf 'FAIL a variable shadowing a builtin broke: %s\n' "$out"; bv_fail=1 ;;
esac
rm -rf "$bv_work"
[ "$bv_fail" = 0 ] || exit 1

[ "$rw_fail" = 0 ] && [ "$bh_fail" = 0 ] || exit 1
