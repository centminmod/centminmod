# fail2ban for Nginx with nftables Bans

Centmin Mod 141.00beta01 can install and manage fail2ban for you. It watches nginx's error logs
and bans IP addresses that nginx's `limit_req` rate limits keep rejecting, such as bots
hammering `wp-login.php`. Bans live in nftables, next to CSF's firewall, and survive `csf -r`.
It is off by default. You turn it on with one setting.

## Overview

```
client ──▶ nftables input hook, priority -1 ──▶ CSF (iptables-nft, priority 0) ──▶ nginx
           table inet f2b-table                                                    │
           (banned IPs: ports 80/443                                               │
            TCP + UDP rejected)                                                    │
                ▲                                                                  │
                └──── fail2ban nginx-limit-req jail ◀── "limiting requests" lines ◀┘
                                                         in vhost error logs
```

**What you get:**
- EPEL's `fail2ban-server` package, managed by `tools/fail2ban.sh`
- the `nginx-limit-req` jail on every vhost error log
- bans in fail2ban's own nftables table, checked before CSF's rules
- an ignore list built from localhost, Cloudflare's IP ranges and your own IPs

**Defaults:** an IP that nginx `limit_req` rejects 5 times within 10 minutes is banned from
ports 80 and 443 (TCP, and UDP for HTTP/3) for 1 hour. Repeat offenders get longer bans, up to
1 week.

## Requirements

- Centmin Mod 141.00beta01 on AlmaLinux, Rocky Linux or another EL8, EL9 or EL10 distribution
  (x86_64).
- The EPEL repository, which Centmin Mod installs. EPEL ships fail2ban 1.0.2 for EL8 and
  1.1.x for EL9 and EL10. Both work the same way here.
- A kernel with nftables support. Every EL8, EL9 and EL10 kernel has it. Some container-based
  VPS (OpenVZ, for example) do not. `tools/fail2ban.sh` checks this before it installs
  fail2ban (it installs `nftables` and `ipcalc` first if they are missing).
- CSF (the Centmin Mod default) or firewalld (`FIREWALLD_DISABLE='n'`). Both work.

## Turn It On

1. Add the setting to `/etc/centminmod/custom_config.inc`:

   ```bash
   FAIL2BAN_INSTALL='y'
   ```

   Optionally list IPs or CIDR ranges that must never be banned: your office, your monitoring
   service, your own servers. Separate them with spaces:

   ```bash
   FAIL2BAN_IGNOREIP='203.0.113.10 192.0.2.0/24'
   ```

2. Install:

   ```bash
   bash /usr/local/src/centminmod/tools/fail2ban.sh install
   ```

   It:
   - refuses an older fail2ban installed from source (see [Older centminmod-fail2ban Installs](#older-centminmod-fail2ban-installs));
   - installs `nftables` and `ipcalc` if they are missing;
   - checks that the kernel accepts fail2ban's nftables rules;
   - installs `fail2ban-server` from EPEL;
   - tests the new configuration;
   - only then writes it and starts fail2ban.

   A typical run looks like this:

   ```
   installing fail2ban-server from EPEL
   wrote /etc/fail2ban/jail.d/centminmod.conf
   wrote /etc/fail2ban/fail2ban.d/centminmod.conf
   wrote /etc/fail2ban/jail.d/centminmod-ignoreip.local
   started fail2ban
   fail2ban is running with jails: nginx-limit-req (bash /usr/local/src/centminmod/tools/fail2ban.sh status for details)
   ```

3. Check it:

   ```bash
   bash /usr/local/src/centminmod/tools/fail2ban.sh status
   ```

Running `install` (or `ensure`) again is safe. It only rewrites files that changed. It reloads
fail2ban only when something did, when an earlier reload failed, or when the `nginx-limit-req`
jail is not running. That reload is for the whole server, so it also drops jails added at
runtime with `fail2ban-client add`. Run it again whenever you change `FAIL2BAN_IGNOREIP` or
the proxies in `/usr/local/nginx/conf/cloudflare_customips.conf` (both feed the ignore list).

Every `cmupdate` also runs `tools/fail2ban.sh ensure cmupdate`. So does every
`tools/csfcf.sh nginx` or `tools/csfcf.sh auto` run that downloads valid Cloudflare lists,
unless `nginx -t` then rejects the new `cloudflare.conf`. On CSF servers, the 12-hourly
`csfcf.sh auto` cron is such a run. While `FAIL2BAN_INSTALL='y'` this is a full `ensure`:
- it installs missing packages;
- it restores a missing or changed managed file and picks up new Cloudflare ranges;
- it enables and starts fail2ban if the service is disabled or stopped.

To keep fail2ban off, set `FAIL2BAN_INSTALL='n'` rather than only stopping the service. While it
is `'n'`, the hook does nothing. Its problems are logged to `/var/log/centminmod-fail2ban.log`.

## What Gets Installed

| Item | Location |
|------|----------|
| Tools | `nftables` and `ipcalc` from the OS repositories, when missing |
| fail2ban | EPEL `fail2ban-server`, plus `fail2ban-selinux` wherever the `selinux-policy-targeted` package is installed (even with SELinux disabled). Not the `fail2ban` meta package, which pulls in firewalld and sendmail settings |
| Jail settings | `/etc/fail2ban/jail.d/centminmod.conf` |
| Ignore list | `/etc/fail2ban/jail.d/centminmod-ignoreip.local` |
| Ban history | `/var/lib/fail2ban/fail2ban.sqlite3`, kept 8 days (`dbpurgeage = 8d` in `/etc/fail2ban/fail2ban.d/centminmod.conf`) |
| Script log | `/var/log/centminmod-fail2ban.log` |
| fail2ban's own log | `/var/log/fail2ban.log` |

The three files under `/etc/fail2ban` start with
`# Managed by Centmin Mod tools/fail2ban.sh`. `install` and `ensure` overwrite them, so don't
edit them. Put your changes in your own `*.local` files instead (see
[Change the Settings](#change-the-settings)). The script never overwrites a file that does
not carry that line.

**Settings in `jail.d/centminmod.conf`:**

They are set in each managed jail's own section (`[nginx-limit-req]` and `[nginx-http-auth]`),
not in `[DEFAULT]`. So a `[DEFAULT]` section in your `jail.local`, or one from another package
such as `fail2ban-systemd`, does not change these settings, and these settings do not change
your other jails (`sshd`, for example). A `[DEFAULT]` key these sections leave unset, such as
`chain`, `usedns` or `bantime.multipliers`, still applies to them.

| Setting | Value | Meaning |
|---------|-------|---------|
| `banaction` | `nftables[type=multiport]` | Bans go into nftables sets |
| `action` | `%(action_)s` | Ban only, through fail2ban's standard `action_` (unless your own `[DEFAULT]` redefines `action_`): a `[DEFAULT]` `action` of yours (one that also sends mail, for example) does not apply here |
| `backend` | `auto` | Reads the log files, even where another `[DEFAULT]` sets `backend = systemd` |
| `maxretry` / `findtime` | `5` / `10m` | 5 rejections within 10 minutes trigger a ban |
| `bantime` | `1h` | First ban lasts 1 hour |
| `bantime.increment` | `true` | Repeat offenders get longer bans |
| `bantime.maxtime` | `1w` | Bans never last longer than 1 week |
| `port` / `protocol` | `http,https` / `tcp,udp` | Only ports 80 and 443 are blocked; SSH stays reachable |

## The Jails

### nginx-limit-req (on)

nginx writes a line like this to the vhost error log whenever `limit_req` rejects a request:

```
2026/11/30 11:09:57 [error] 1234#1234: *901 limiting requests, excess: 1.000 by zone "xwplogin", client: 198.51.100.77, server: example.com, request: "POST /wp-login.php HTTP/1.1", host: "example.com"
```

The jail reads `/home/nginx/domains/*/log/error.log` and `/var/log/nginx/localhost.error.log`.
It only bans when a vhost uses `limit_req`. WordPress sites created by centmin.sh menu 22 or
`nvwp.sh` already do:
- `wp-login.php` is limited with `limit_req zone=xwplogin burst=1 nodelay;` (zone `xwplogin`,
  40 requests per minute);
- `xmlrpc.php` with zone `xwprpc`.

To protect another location, define a zone in the `http {}` block of `nginx.conf` and use it in
the vhost:

```nginx
# nginx.conf http {} block
limit_req_zone $binary_remote_addr zone=mylogin:10m rate=10r/m;

# vhost server {} block
location = /login {
    limit_req zone=mylogin burst=5 nodelay;
    # ... the rest of the location as before
}
```

**New vhosts** created with centmin.sh menu 2 or 22, `nv.sh` or `nvwp.sh` are registered
automatically while fail2ban is running. `tools/fail2ban-register-vhost.sh` reloads the jail,
which keeps current bans, and confirms that the new error log is monitored; if the log does not
exist yet, it says so and tells you to reload the jail later. For a vhost you set up by hand,
reload the jail yourself:

```bash
fail2ban-client reload nginx-limit-req
```

### nginx-http-auth (off)

This jail bans repeated HTTP basic auth failures. It is set up but left off, because the
filter that fail2ban ships for it can be tricked:
- nginx writes the client's `Referer` header unchanged at the end of the error log line;
- the filter's user name pattern can match text placed there.

So a crafted request can make the filter ban an IP of the attacker's choosing instead of the
client. On a Centmin Mod test server, one request with a crafted `Referer` made
`fail2ban-regex` pick a made-up IP.

If you accept that risk, turn it on in your own file:

```ini
# /etc/fail2ban/jail.d/zz-local.local
[nginx-http-auth]
enabled = true
```

Then run `fail2ban-client reload`.

## Sites Behind Cloudflare

When a site is proxied through Cloudflare (orange cloud), visitors connect to Cloudflare, and
Cloudflare connects to your server. Two things follow.

**1. nginx must log the visitor's real IP, not Cloudflare's.**

Centmin Mod maintains the list of Cloudflare's IP ranges in
`/usr/local/nginx/conf/cloudflare.conf`:
- `tools/csfcf.sh nginx` builds it from a complete, valid download. It keeps the new copy only
  if `nginx -t` passes with it. If `nginx -t` was already failing for another reason, it keeps
  the new copy but does not reload nginx, and reports the error;
- on CSF servers, a cron job refreshes it every 12 hours.

The file is not used until you include it. The simplest way is to turn on the
`include /usr/local/nginx/conf/cloudflare.conf;` line near the top of the `http {}` block in
`/usr/local/nginx/conf/nginx.conf`, so it applies to every site:

```bash
bash /usr/local/src/centminmod/tools/fail2ban.sh realip on
```

This:
- refreshes `cloudflare.conf` first (a `tools/csfcf.sh nginx` run, which also rebuilds the
  fail2ban ignore list while `FAIL2BAN_INSTALL='y'`);
- checks that `nginx -t` passes before it changes `nginx.conf`;
- uncomments the include line;
- reloads nginx only if `nginx -t` passes, and otherwise puts `nginx.conf` back.

The include line must be on a line of its own (a trailing comment is fine); a line it shares
with another directive is left alone and reported. It refuses while the Incapsula include
(`incapsula.conf`) is on, because that sets the real IP header too. It also refuses a
`cloudflare.conf` that was never refreshed: the copy installed with nginx lacks the
`cloudflare_customips.conf` include. `realip off` comments the line out again. Run either one
again when the include is already in that state, and it reloads nginx, which finishes an
earlier run whose reload failed. Neither needs `FAIL2BAN_INSTALL='y'`.

Check the setup at any time:

```bash
bash /usr/local/src/centminmod/tools/fail2ban.sh realip check
```

It reports:
- whether the include is on, and how many vhost config files include `cloudflare.conf`
  themselves;
- a warning when the Incapsula include is on too;
- how many Cloudflare ranges there are, and when the file last changed (an unchanged refresh
  leaves that time alone);
- when no cron job refreshes `cloudflare.conf`, the cron line to add;
- any other addresses nginx trusts, with a `DANGER` line for an entry such as `0.0.0.0/0`
  that trusts every client;
- the result of a test request from 127.0.0.1 with a forged `X-Forwarded-For` header. It
  should be ignored, unless you trust a local proxy on 127.0.0.1, which the test reports:

```
spoof test: OK, a forged X-Forwarded-For from 127.0.0.1 (not a trusted proxy) was ignored
```

Notes:
- **Per vhost instead:** to apply it to some sites only, uncomment
  `include /usr/local/nginx/conf/cloudflare.conf;` in those vhosts instead, then run
  `nginx -t && ngxreload`. To do this for new vhosts automatically, set
  `VHOSTCTRL_CLOUDFLAREINC='y'` in `custom_config.inc`; centmin.sh menus 2 and 22 and `nv.sh`
  read it, but `nvwp.sh` run on its own does not.
- **firewalld servers:** the 12-hour refresh cron is only installed with CSF. When no refresh
  job exists, `realip on` and `realip check` print the cron line to add.
- **Which header nginx reads:** nginx takes the visitor IP from the last entry of the
  `X-Forwarded-For` header, which Cloudflare sets to the address that connected to it. It
  does this only for requests from Cloudflare's IP ranges; anyone else's header is ignored.
- **Your own proxies:** if you put your own load balancer or proxy in front of nginx, add its
  IPs with `set_real_ip_from` in `/usr/local/nginx/conf/cloudflare_customips.conf`. Only do
  this for a proxy that adds the address that connected to it as the last entry of
  `X-Forwarded-For`. nginx and HAProxy do not do this by default; you have to configure it:
  - nginx: `proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;`
  - HAProxy: `option forwardfor`

  A proxy that passes the client's `X-Forwarded-For` through unchanged lets any client
  choose the IP that nginx logs, and so the IP that fail2ban bans.

  The IPs in `cloudflare_customips.conf` are in fail2ban's ignore list too. After you change
  the file, reload nginx so it trusts the new list, then rebuild fail2ban's ignore list. The
  `&&` keeps fail2ban's list unchanged when nginx did not load the new one:

  ```bash
  nginx -t && ngxreload && bash /usr/local/src/centminmod/tools/fail2ban.sh ensure
  ```

**2. A ban on your server does not stop visitors who come through Cloudflare.**

Their connections come from Cloudflare's IPs, which are never banned: Cloudflare's ranges are
in the ignore list, so one abusive visitor cannot get Cloudflare itself blocked. The
`tools/csfcf.sh nginx` and `auto` runs described in [Turn It On](#turn-it-on) rebuild the
ignore list, so new Cloudflare ranges reach it right away. The nftables ban still stops anyone connecting to your server's IP directly,
bypassing Cloudflare.
To block a visitor for traffic that goes through Cloudflare, use Cloudflare's own tools (WAF
custom rules, rate limiting rules or IP Access rules) in the Cloudflare dashboard.

## Check Bans and Unban

```bash
# overview: settings, managed files, jails, bans with end times, the nftables table
bash /usr/local/src/centminmod/tools/fail2ban.sh status

# one jail
fail2ban-client status nginx-limit-req

# current bans with start time, duration and end time
fail2ban-client get nginx-limit-req banip --with-time

# the nftables sets themselves (the table appears with the first ban)
nft list table inet f2b-table

# unban an IP
fail2ban-client set nginx-limit-req unbanip 198.51.100.77

# ban an IP by hand (it is unbanned when the ban time ends)
fail2ban-client set nginx-limit-req banip 198.51.100.77
```

## Change the Settings

Never ban your own IPs: add them to `FAIL2BAN_IGNOREIP` in
`/etc/centminmod/custom_config.inc`, then run:

```bash
bash /usr/local/src/centminmod/tools/fail2ban.sh ensure
```

The managed jails use only this ignore list. An `ignoreip` in your own `[DEFAULT]` section
still applies to your other jails, but not to these, so put your never-ban IPs in
`FAIL2BAN_IGNOREIP` too. To add IPs for one managed jail in your own file, keep the managed
list with `%(known/ignoreip)s`, or you replace it, Cloudflare's ranges included. Use a
`jail.d/*.local` file whose name sorts after `centminmod-ignoreip.local`, such as
`zz-local.local`: an `ignoreip` in `jail.local` or in an earlier-sorting `.local` file is
replaced by the managed list.

```ini
# /etc/fail2ban/jail.d/zz-local.local
[nginx-limit-req]
ignoreip = %(known/ignoreip)s 203.0.113.50
```

An IP that is allowed in CSF (`csf.allow`) can still be banned by fail2ban, because fail2ban's
table is checked first. Put the IPs you never want blocked in `FAIL2BAN_IGNOREIP` as well.
Adding an IP to the ignore list does not lift a ban it already has: unban it as shown in
[Check Bans and Unban](#check-bans-and-unban).

To change ban lengths or thresholds, create your own file. fail2ban reads `jail.local` and
`jail.d/*.local` after the managed `jail.d/centminmod.conf`, so a `[nginx-limit-req]` setting
there wins:

```ini
# /etc/fail2ban/jail.d/zz-local.local
[nginx-limit-req]
maxretry = 10
findtime = 5m
bantime = 2h
```

```bash
fail2ban-client -t && fail2ban-client reload
```

## CSF, firewalld and nftables.service

- **`csf -r` and CSF restarts** do not touch fail2ban's bans. They live in their own table
  (`inet f2b-table`), which CSF never changes. Restarting or stopping `iptables.service` does
  not touch them either.
- **firewalld:** EPEL's `fail2ban.service` is `PartOf=firewalld.service`, so stopping or
  restarting firewalld stops or restarts fail2ban too. `tools/fail2ban.sh status` warns when
  fail2ban is not running while `FAIL2BAN_INSTALL='y'`.
- **Never enable or start `nftables.service`** on these servers. Stopping or reloading it runs
  `nft flush ruleset`, which deletes every nftables rule on the server: fail2ban's bans and
  all of CSF's rules (CSF on EL8+ uses iptables-nft). Centmin Mod disables it when it installs
  CSF. `tools/fail2ban.sh status` warns if it is enabled or running.

## Older centminmod-fail2ban Installs

The older [centminmod-fail2ban](https://github.com/centminmod/centminmod-fail2ban) script
installed fail2ban from source:
- into `/usr/local`, with its own systemd unit;
- with a `jail.local` that banned through CSF (`csf -d`).

`tools/fail2ban.sh` does not change such an install: `install` refuses to run. To see what the
old install left behind, run:

```bash
bash /usr/local/src/centminmod/tools/fail2ban.sh migrate --check
```

It shows:
- the files of the source install;
- whether the old fail2ban service is running and from where;
- the jails enabled in `/etc/fail2ban/jail.local`, marking those built on filters with known
  problems, and how many `action = csfdeny` lines it has (jails banning through CSF);
- custom action files (`csfdeny`, `abuseipdb`, `cloudflare`, `cloudflaretoken`);
- the number of current bans per running jail;
- how many entries its jails added to `/etc/csf/csf.deny`, with up to 5 examples.

It changes nothing, and exits with code 1 when it finds an old install (0 when there is none).

To switch, back up and remove the old install first. In the commands below:
- nothing is removed unless the service stopped and the backup move succeeded;
- only the old install's own files are candidates, and each is removed only when `rpm`
  reports it is not owned by any package;
- every fail2ban package still installed is updated, then reinstalled, which restores its own
  files, so this also works where EPEL packages were installed on top of the old files.

```bash
systemctl stop fail2ban
systemctl disable fail2ban
! systemctl is-active --quiet fail2ban && mv /etc/fail2ban /etc/fail2ban.old-$(date +%F-%H%M%S) && {
  for f in /usr/local/bin/fail2ban-client /usr/local/bin/fail2ban-server /usr/local/bin/fail2ban-regex \
    /usr/local/bin/fail2ban-testcases /usr/local/bin/fail2ban-python \
    /usr/local/lib*/python3*/site-packages/fail2ban /usr/local/lib*/python3*/site-packages/fail2ban-* \
    /usr/lib/systemd/system/fail2ban.service /etc/systemd/system/fail2ban.service.d/pythonpath.conf \
    /usr/lib/tmpfiles.d/fail2ban.conf /etc/logrotate.d/fail2ban /etc/init.d/fail2ban; do
    [ -e "$f" ] || continue
    case "$(LC_ALL=C rpm -qf "$f" 2>&1)" in *"is not owned by any package"*) rm -rf "$f" ;; esac
  done
  systemctl daemon-reload
  pkgs=$(rpm -qa --qf '%{NAME}\n' 'fail2ban*')
  [ -z "$pkgs" ] || { dnf -y --enablerepo=epel upgrade $pkgs && dnf -y --enablerepo=epel reinstall $pkgs; }
}
```

Other files in `/etc/systemd/system/fail2ban.service.d/` are your own drop-ins and stay.

Afterwards, `/etc/fail2ban` depends on how fail2ban was installed:
- **Source only (the usual case):** no package is reinstalled, so `/etc/fail2ban` stays
  missing. That is expected: `install` installs `fail2ban-server`, which creates it.
- **With fail2ban packages too:** the reinstall puts `/etc/fail2ban` back. If it is still
  missing, run `dnf -y --enablerepo=epel reinstall fail2ban-server` before you install.

Jails of your own from the old `jail.local` (for example `sshd`) are in the
`/etc/fail2ban.old-*` backup. After the install, copy the ones you still want into a file such
as `/etc/fail2ban/jail.d/zz-local.local`, then load them:

```bash
fail2ban-client -t && fail2ban-client reload
```

The old jails added their bans to CSF's deny list, marked with this comment:

```
Added by Fail2Ban for <jail name>
```

Review them with:

```bash
grep 'Added by Fail2Ban' /etc/csf/csf.deny
```

Then remove the ones you no longer want with `csf -dr <ip>`. Finally, set
`FAIL2BAN_INSTALL='y'` and run `bash /usr/local/src/centminmod/tools/fail2ban.sh install`.

Do not reuse the old repository's filters. Several of them:
- cannot be compiled;
- match nothing in Centmin Mod's current log formats;
- can be tricked into banning the wrong IP.

## Turn It Off

1. Set `FAIL2BAN_INSTALL='n'` in `/etc/centminmod/custom_config.inc`. The uninstall refuses
   to run while it is anything but `'n'` (or `'N'`).
2. The uninstall first tests that the fail2ban config still loads without the managed files.
   When jails of your own are left, it also runs the full test (`fail2ban-client -t`), which
   checks that their log files exist. It changes nothing if either test fails. Common causes:
   - you keep a managed jail enabled in a file of your own, and its `ignoreip` uses
     `%(known/ignoreip)s`, which needs the managed ignore list: remove that line first;
   - a jail of yours reads a log file that no longer exists: fix or disable that jail first.
3. Remove the managed files:

   ```bash
   bash /usr/local/src/centminmod/tools/fail2ban.sh uninstall
   ```

   If no other jails are configured, fail2ban is stopped and disabled, and its nftables table
   disappears with it. If you configured jails of your own, fail2ban keeps running for them
   (jails added at runtime with `fail2ban-client add` are not counted).
4. If no other jails are left, you can also remove the package (the uninstall prints this
   command only then):

   ```bash
   dnf remove fail2ban-server
   ```

## Troubleshooting

| Message or symptom | Cause and fix |
|--------------------|---------------|
| `FAIL2BAN_INSTALL is not 'y'` | Set it in `/etc/centminmod/custom_config.inc` first |
| `found fail2ban installed by the old centminmod-fail2ban script` | Run `tools/fail2ban.sh migrate --check`, then see [Older centminmod-fail2ban Installs](#older-centminmod-fail2ban-installs) |
| `this kernel does not accept fail2ban's nftables rules` | The kernel or container has no nftables support. On container VPS, ask your provider |
| `EPEL repo not found` | Install EPEL: `dnf install epel-release` |
| `... exists and is not managed by tools/fail2ban.sh` | A file of yours uses a managed file's name. Rename it, for example to `zz-local.local` |
| `could not stage the fail2ban config` | `/etc/fail2ban` is missing or unreadable, for example after the migration steps when the package reinstall failed. Run `dnf -y --enablerepo=epel upgrade fail2ban-server`, then `dnf -y --enablerepo=epel reinstall fail2ban-server`. If an `ipcalc` error comes just before it, see that row |
| `ipcalc -c rejected 127.0.0.1/8` | The `ipcalc` command is broken, so the ignore list would be empty, Cloudflare's ranges included. Nothing was changed. Check it with `rpm -V ipcalc` and reinstall it: `dnf -y reinstall ipcalc` |
| `another tools/fail2ban.sh run held /run/centminmod-fail2ban.lock` | Another `install`, `ensure` or `uninstall` (from `cmupdate` or the `csfcf.sh` cron, for example) was still running after 120 seconds. Wait for it to finish, then run the command again |
| `the fail2ban config does not load without the managed files` | `uninstall` changed nothing. Usually a jail you keep enabled in a `.local` file of yours uses `%(known/ignoreip)s` in its `ignoreip`: remove that, then run `uninstall` again |
| `the fail2ban config test fails without the managed files` | `uninstall` changed nothing. A jail of yours fails the full test, usually because its log file no longer exists. The message ends with the test's last lines. Fix or disable that jail, then run `uninstall` again |
| `fail2ban config test failed, nothing changed` | The test of the new configuration failed, so no fail2ban file was changed (missing packages may already be installed). The message ends with the test's last lines. Often one of your own `*.local` files has an error, which `fail2ban-client -t` also shows |
| `jail nginx-limit-req is not running` | See `/var/log/fail2ban.log`. If you turned the jail off in a file of your own, `ensure` (which `cmupdate` and the `csfcf.sh` cron also run) reloads fail2ban and reports this every time: to stop using it, set `FAIL2BAN_INSTALL='n'` and run `uninstall` instead |
| `not managed:` in `status` | A file of yours has a managed file's name. `install` and `ensure` refuse to replace it: rename it, for example to `zz-local.local` |
| A vhost set up by hand is not monitored | Run `fail2ban-client reload nginx-limit-req`. Vhosts created by centmin.sh menu 2 or 22, `nv.sh` or `nvwp.sh` are registered automatically |
| Nothing is ever banned | The vhost does not use `limit_req`, or the site is behind Cloudflare without the `cloudflare.conf` include, so every logged IP is a Cloudflare IP. See `tools/fail2ban.sh realip check` |
| `the incapsula.conf include is on ...` | `realip on` refuses while the Incapsula include is on in `nginx.conf`. Use one of the two |
| `nginx -t already fails before any change` | `realip` left `nginx.conf` unchanged (`realip on` may already have refreshed `cloudflare.conf`). Fix the error `nginx -t` shows, then run it again |
| `could not write .../nginx.conf, file restored` | `realip` could not write `nginx.conf` (a full disk or a read-only file, for example) and put the original back. Fix that, then run it again |
| `nginx -t failed with the cloudflare.conf include on` | `nginx.conf` was put back. `nginx -t` passed before the change, so the error came from the include, often a bad line in `cloudflare_customips.conf`: fix it, then run `realip on` again |
| `no cloudflare.conf include line in the http {} block` | Add `include /usr/local/nginx/conf/cloudflare.conf;` to the `http {}` block of `nginx.conf`, on a line of its own |
| `could not turn the cloudflare.conf include ... (it must be on a line of its own)` | The include shares its line with another directive. Move it to a line of its own, then run `realip` again |
| `cloudflare.conf has N set_real_ip_from lines` | The file does not hold Cloudflare's ranges. Run `bash /usr/local/src/centminmod/tools/csfcf.sh nginx` |
| `cloudflare.conf does not include cloudflare_customips.conf` | The file is the copy installed with nginx and was never refreshed. Run `bash /usr/local/src/centminmod/tools/csfcf.sh nginx`, then `realip on` again |
| `nginx -t or the nginx reload failed` | `realip` found the include already in place but could not reload nginx. Run `nginx -t` |
| `FAIL2BAN_IGNOREIP entry '...' is not an IP address or CIDR` | Fix the entry in `custom_config.inc` and run `bash /usr/local/src/centminmod/tools/fail2ban.sh ensure` |

Check an error log against the filter without banning anything:

```bash
fail2ban-regex /home/nginx/domains/example.com/log/error.log /etc/fail2ban/filter.d/nginx-limit-req.conf
```
