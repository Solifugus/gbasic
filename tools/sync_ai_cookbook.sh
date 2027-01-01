#!/usr/bin/env bash
# The AI cookbook shares the xlsx cookbook's sync harness -- one
# implementation, so the cookbooks cannot drift apart in behaviour.
exec "$(dirname "$0")/sync_xlsx_cookbook.sh" docs/ai_cookbook.md examples/ai_cookbook
