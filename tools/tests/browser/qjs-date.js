// local time in scripts (DESIGN D128, patch 0045), run with TZ=Europe/Stockholm by tools/browser-host-test.sh
function p(d) { return d.toISOString() + ' ' + d.getTimezoneOffset() + ' ' + d.getHours() + ':' + d.getMinutes() + ' ' + d.getDate(); }
print(p(new Date(Date.UTC(2026, 6, 14, 12, 0, 22))));
print(p(new Date(Date.UTC(2026, 0, 15, 11, 20, 30))));
print(new Date(1784030422000).toString().slice(0, 33));
// the fields read as local time, every half hour round both changes of 2026 and one a day elsewhere
var h = 0;
for (var i = 0; i < 24; i++) print(p(new Date(2026, 2, 29, 0, i * 30)));
for (i = 0; i < 24; i++) print(p(new Date(2026, 9, 25, 0, i * 30)));
for (i = 0; i < 366 * 12; i++) { var d = new Date(2015, 0, i, 13, 7); h = (h * 31 + d.getTime() / 60000 + d.getHours() * 7) % 1000003; }
print(h);
print(new Date('2026-07-14T14:00:22').getTime(), Date.parse('Tue, 14 Jul 2026 14:00:22 +0200'));
