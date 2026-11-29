' Random usages and prices for the cost oracle (tests/llm/cost_oracle.py):
' one line a case, "CUR in out cache_read cache_write p_in p_out p_cr p_cw
' answer", each price the text it was made from ("-" for one left out), the
' answer llm.cost's in the currency's smallest stored unit (minor unit and
' four guard digits), or "unknown". The oracle prices each from the text alone.
' usage: gbasic cost_cases.bas SEED COUNT
load llm

function next_state(s)
    return mod(s * 1103515245 + 12345, 2147483648)
end function

program main(args)
    s = number(args[0])
    n = number(args[1])
    curs = ["USD", "JPY", "BHD", "EUR"]
    minor = { USD: 2, JPY: 0, BHD: 3, EUR: 2 }
    kinds = ["input", "output", "cache_read", "cache_write"]
    for c = 1 to n
        s = next_state(s)
        cur = curs[mod(s, 4)]
        usage = {}
        line = cur
        for each k in kinds
            s = next_state(s)
            t = mod(s, 7)
            v = mod(floor(s / 8), 3000000)
            if t = 0 then
                v = 0
            else if t = 1 then
                v = mod(v, 10)
            end if
            usage[k] = v
            line = line + " " + string(v)
        next
        price = {}
        for each k in kinds
            s = next_state(s)
            ' a price with up to minor + 4 decimals, as money holds it
            places = minor[cur] + 4
            units = mod(floor(s / 4), 200000000)
            if mod(s, 9) = 0 then
                line = line + " -"
            else
                text = string(units)
                while len(text) <= places
                    text = "0" + text
                end while
                if places > 0 then
                    text = left(text, len(text) - places) + "." + right(text, places)
                end if
                price[k] = money.of(cur, text)
                line = line + " " + text
            end if
        next
        got = llm.cost(usage, price)
        if is_unknown(got) then
            line = line + " unknown"
        else
            scale = 1
            for i = 1 to minor[cur] + 4
                scale = scale * 10
            next
            line = line + " " + string(got * scale)
        end if
        print line
    next
end program
