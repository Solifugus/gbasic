' Text from outside, by hand (Matthew, 2026-12-01): a fraction of a second
' accepted, dropped and said once a site (2123); an ISO 8601 duration read
' beside gBASIC's words. Each refusal keeps its own cause.
for each t in ["2026-12-01T10:00:00.5Z", "2026-12-01T10:00:00.1234567+05:30", "2026-12-01T10:00:00,25Z", "2026-12-01T10:00:00.000Z", "2026-12-01 10:00:00.5", "2026-12-01T10:00:00.Z", "2026-12-01T10:00.5Z", "2026-02-30T10:00:00.5Z", "2026-12-01T10:00:00Z"]
    on error goto next
    d = {datetime}t
    if error then
        print t + "  REFUSED: " + error.message
    else
        print t + "  -> " + string(d)
    end if
    on error stop
end for
for each t in ["10:00:00.5", "23:59:59.999", "10:00:00", "10:00.5"]
    on error goto next
    d = {time}t
    if error then
        print t + "  REFUSED: " + error.message
    else
        print t + "  -> " + string(d)
    end if
    on error stop
end for
x:datetime = "2026-12-01T10:00:00.75Z"
print x
for each t in ["P1DT2H30M", "-P1Y2M", "PT45S", "P2W", "P1Y2M3W4DT5H6M7S", "PT1.5S", "PT0.000S", "PT0S", "2 hours 30 minutes", "P", "PT", "P1H", "PT1D", "P1.5D", "P2D1Y", "P1DT", "P1D x", "p1d", "P1DT2H3H"]
    on error goto next
    d = {duration}t
    if error then
        print t + "  REFUSED: " + error.message
    else
        print t + "  -> " + string(d)
    end if
    on error stop
end for
