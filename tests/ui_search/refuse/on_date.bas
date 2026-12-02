window w( title: "T" )
    form to edit r
        field d( label: "D", type: {date}, clearable: true )
    end form
end window
r = { d: {date}"2027-01-02" }
ui.open(w)
