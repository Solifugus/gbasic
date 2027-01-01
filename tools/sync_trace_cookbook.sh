#!/usr/bin/env bash
# The trace cookbook shares the xlsx cookbook's sync harness -- one
# implementation, so the cookbooks cannot drift apart in behaviour.
exec "$(dirname "$0")/sync_xlsx_cookbook.sh" docs/trace_cookbook.md examples/trace_cookbook
