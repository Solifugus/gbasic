# source_sections: the shared oracle

Copied by hand from gBASIC Studio's `tests/sections_fixtures/` at Studio commit
**10ac29e** (64a7943's thirteen and `prose_after_the_error`) (generated there from `lib/studio_sections.bas`'s `derive`, unchanged
since 5923275, by `tests/drivers/sections_fixtures.bas write`). Each `NAME.bas`
is a document and `NAME.expected.json` the sections Studio derives for it, in
the fields agreed for `source_sections(text)` on 2026-12-01.

Never edit an `.expected.json` here. When Studio changes the rule it
regenerates them and names the new commit; copy the whole set again and change
the commit above. `emit.bas` is ours: it prints `source_sections` of a file as
JSON for `tests/run_source_sections.sh`.
