-- a table, rows, a query across lines, and each kind of answer
create table cust (id integer primary key, name text, bal money(USD), since date);
insert into cust values (1, 'Ana; Bo', 12.5, '2026-01-05'), (2, null, 3, null);
insert into cust values (3, 'it''s /* not */ a comment', -0.25, '2026-11-29'); /* trailing */
select * from cust
 order by id;   -- a comment after it
select id from cust where id > 5;
select count(*) as n, sum(bal) as total from cust;
update cust set name = 'Cy' where id = 2;
.tables
.schema cust
create index cust_name on cust (name);
.schema cust
begin;
delete from cust where id = 2;
select count(*) as left_ from cust;
rollback;
select name from cust order by id;
begin read;
select id from cust where id = 1;
commit;
.help
