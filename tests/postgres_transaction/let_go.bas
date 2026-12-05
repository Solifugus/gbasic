' A connection never closed, with a transaction open when the program ends:
' rolled back, and said (2134), with no place named since no statement runs.
load pg
db = pg.connect({})
pg.begin(db)
pg.exec(db, "select 1")
print "done"
