# WordPress Full Page Cache with Cache Enabler (centmin.sh Menu 22)

centmin.sh menu 22 creates a WordPress site with a full page cache. With the Cache Enabler
choice, WordPress saves each page as a static HTML file, and nginx sends that file to the next
visitor without running PHP. This guide covers how Centmin Mod 141.00beta01 sets up Cache
Enabler, how to check and clear the cache, how to move an existing site to the latest Cache
Enabler, and how 141.00beta01 differs from 140.00beta01 and 132.00stable.

---

## Table of Contents

- [How it works](#how-it-works)
- [Which Cache Enabler version](#which-cache-enabler-version)
- [Create a site](#create-a-site)
- [What menu 22 sets up](#what-menu-22-sets-up)
- [Query strings](#query-strings)
- [Mobile visitors](#mobile-visitors)
- [Check which layer served a page](#check-which-layer-served-a-page)
- [Clear the cache](#clear-the-cache)
- [Let a page that sets a cookie be cached](#let-a-page-that-sets-a-cookie-be-cached)
- [Existing sites and servers](#existing-sites-and-servers)
- [Move a site to the latest Cache Enabler](#move-a-site-to-the-latest-cache-enabler)
- [How 141.00beta01 differs from 140.00beta01 and 132.00stable](#how-14100beta01-differs-from-14000beta01-and-13200stable)
- [Benchmarks](#benchmarks)
- [Settings reference](#settings-reference)
- [Troubleshooting](#troubleshooting)

---

## How it works

```
visitor ──▶ nginx: does wp-content/cache/cache-enabler/<host><path><scheme>-index.html exist?
              │
              ├─ yes ─▶ nginx sends it (the .gz copy to gzip browsers). PHP is not used.
              │
              └─ no ──▶ index.php ─▶ WordPress renders the page
                                      ├─ Cache Enabler saves it as <scheme>-index.html
                                      └─ the menu 22 mu-plugin writes <scheme>-index.html.gz
```

nginx sends a request to PHP instead of the cache file for:

- POST requests;
- logged-in users, commenters, password-protected posts and WooCommerce carts (cookies);
- wp-admin, wp-login.php, xmlrpc.php, feeds, sitemaps, `/wp-json/`, and WooCommerce cart,
  checkout and account pages;
- any query string, except one made only of tracking parameters such as `utm_source` (see
  [Query strings](#query-strings));
- mobile and tablet visitors, when the site excludes them (the default, see
  [Mobile visitors](#mobile-visitors)).

Cache Enabler itself never caches a request other than GET, a response other than 200, a
logged-in user or commenter, a search, a feed, or a request whose `Accept` header lacks
`text/html`.

## Which Cache Enabler version

| Choice | 141.00beta01 | How to choose it |
|--------|--------------|------------------|
| Latest Cache Enabler from WordPress.org (1.8.17 when tested) | Default | Menu 22 cache option 1, `nvwp -c cacheenabler` |
| Cache Enabler 1.4.9 (2020), blocked from updates | Opt-in | `CACHE_ENABLER_LEGACY_CACHE='y'` in `/etc/centminmod/custom_config.inc`, or `nvwp -c cacheenabler-legacy` |

The latest Cache Enabler is the default because 1.4.9:

- caches a page that sets a cookie, so a per-visitor value printed in that page, such as a
  token, is sent to later visitors;
- lacks the CVE-2026-19253 fix (Cache Enabler 1.8.17);
- doesn't clear posts edited through WP-CLI, the REST API or XML-RPC until the daily clear.

Menu 22 needs Cache Enabler 1.8.17 or newer, the first release with the CVE-2026-19253 fix. If
WordPress.org serves an older version, or a setting fails, menu 22 deactivates Cache Enabler, so
the site runs without the page cache instead of caching what it should not. It then prints the
command that finishes the setup once the cause is fixed:

```
Error: Cache Enabler 1.8.17 setup failed, the site runs without the page cache
fix the cause, then run: centmin-cli.sh wpcache migrate domain.com
```

A 1.4.9 site prints a reminder of the same command, which
[moves it to the latest Cache Enabler](#move-a-site-to-the-latest-cache-enabler) later. The same
command updates any other release older than 1.8.17, 1.8.0 to 1.8.16 included; a site already on
1.8.17 or newer keeps its version.

## Create a site

**Interactive:** run `centmin.sh`, choose menu 22, and at the cache question choose option 1,
"KeyCDN Cache Enabler". Menu 22 confirms the version:

```
you selected option 1 (KeyCDN Cache Enabler latest) [wpscache=n]
```

**Command line:** `nvwp` runs menu 22 without prompts.

```bash
nvwp -d domain.com -e admin@domain.com -s y -u ftpusername -c cacheenabler
```

- `-c cacheenabler-legacy` installs 1.4.9 instead.
- Without `-c`, the site gets `cacheenabler`, or `cacheenabler-legacy` when
  `CACHE_ENABLER_LEGACY_CACHE='y'`.
- `-p 74` runs the site on a PHP-FPM slot, see
  [Multiple PHP-FPM Versions](php-fpm-multi-version.md).
- Other answers come from `CMWP_*` variables, for example
  `CMWP_SUBDIR=blog CMWP_EXCLUDE_MOBILE=n nvwp -d domain.com -e admin@domain.com -u ftpusername`.
  `nvwp` with no options prints them all; the full list is at the top of `inc/wpsetup.inc`.

## What menu 22 sets up

**Cache Enabler settings** (latest Cache Enabler):

| Setting | Value | Why |
|---------|-------|-----|
| `cache_expires`, `cache_expiry_time` | 1, 6 | Cache Enabler deletes pages older than 6 hours, in an hourly WP-Cron job. WP-Cron runs only when a request reaches PHP, so on a quiet site that nginx serves from the cache, it can run late. nginx doesn't check a file's age |
| `clear_site_cache_on_saved_post`, `clear_site_cache_on_saved_comment`, `clear_site_cache_on_changed_plugin` | 1 | A post, comment or plugin change clears the whole site's cache, so lists, archives and widgets don't go stale |
| `compress_cache` | 0 | With 1, a gzip browser's request writes only the `.gz` file, and nginx looks for the `.html` file. The mu-plugin writes the `.gz` copy instead |
| `mobile_cache` | 1 | Mobile pages go to separate `-mobile` files, so a mobile page never ends up in the file nginx sends to desktop visitors |
| `convert_image_urls_to_webp` | 0 | |
| `excluded_query_strings` | A regex that matches any parameter outside the tracking list | See [Query strings](#query-strings) |

**The mu-plugin** `wp-content/mu-plugins/cmwp-cache-enabler.php` does two things:

- **Skips pages that set a cookie.** Cache Enabler doesn't look at response headers. A cached
  copy of a page that sets a per-visitor cookie, or prints a per-visitor value with it, would be
  sent to every later visitor. See
  [Let a page that sets a cookie be cached](#let-a-page-that-sets-a-cookie-be-cached).
- **Writes a `.gz` copy** beside each new `.html` file, for nginx's `gzip_static`. It reads the
  `.html` under a shared lock, skips a file that another request has replaced, writes to a
  temporary file and renames it into place, and removes the copy if a cache clear deleted the
  `.html` meanwhile.

**nginx:**

- `/usr/local/nginx/conf/wpincludes/domain.com/wpcacheenabler_domain.com.conf` works out the
  cache file name and the cases above that go to PHP.
- `/usr/local/nginx/conf/wpcacheenabler_map.conf` holds the tracking parameter and mobile maps,
  shared by every Cache Enabler site on the server.
- `location /` in the site's vhost has `try_files $cache_enabler_uri_webp $cache_enabler_uri
  $uri $uri/ ...` and `open_file_cache off;`. With the server-wide
  `open_file_cache_valid 120s`, nginx could keep sending a cleared page for up to 2 minutes.
  Static files outside `location /` keep the file cache.

**Cron jobs:** a daily job removes the site's whole Cache Enabler cache (`16 23 * * *`, with a
random delay), and `/root/tools/wp_updater_domain.com.sh` updates the site's plugins every 8
hours, then gives the site's files back to nginx.

## Query strings

A request with a query string is not served from the cache, unless every parameter in it is a
tracking parameter:

```
fbclid ref mc_cid mc_eid utm_source utm_medium utm_campaign utm_term utm_content utm_expid
gclid fb_action_ids fb_action_types fb_source age-verified usqp cn-reloaded _ga _ke
```

Such a request gets the cached page of its path. Parameter names are case-sensitive, as in
Cache Enabler.

| Request | Result |
|---------|--------|
| `/?utm_source=newsletter` | The cached `/` page |
| `/?gclid=abc&fbclid=def` | The cached `/` page |
| `/?s=refund` | WordPress (a search) |
| `/?utm_source=x&page=2` | WordPress (`page` isn't a tracking parameter) |
| `/?fbclidx=1` | WordPress (not an exact name) |

nginx (the `$q_ignorearg` map) and Cache Enabler (`excluded_query_strings`) use the same list,
so Cache Enabler never saves a page for a query that nginx would answer from the cache.

To send visitors with tracking-only queries a 302 redirect to the bare path instead, uncomment
`#rewrite ^ $uri? redirect;` in the site's `wpcacheenabler_domain.com.conf` and reload nginx.

## Mobile visitors

| `CMWP_EXCLUDE_MOBILE` (menu 22 question) | nginx | Cache Enabler |
|------------------------------------------|-------|---------------|
| `y` (default) | Sends mobile and tablet visitors to PHP | Serves them its own `-mobile` copy, made from a mobile page |
| `n` | Sends everyone the desktop file | Writes `-mobile` copies too, but nginx doesn't use them |

Use `n` only when the theme sends the same HTML to phones and desktops.

Cache Enabler 1.4.9 (`cacheenabler-legacy`) doesn't check the user agent. PHP serves mobile
visitors its desktop copy. When a mobile visitor's request makes the first copy of a page, that
mobile page is the copy everyone gets.

## Check which layer served a page

Cache Enabler only caches requests that accept `text/html`, so send that header:

```bash
curl -s -o /dev/null -D - -H 'Accept: text/html' -H 'Accept-Encoding: gzip' https://domain.com/ | grep -iE '^(content-encoding|x-cache-handler)'
curl -s -H 'Accept: text/html' https://domain.com/ | grep -o 'Cache Enabler by KeyCDN[^>]*'
```

| Layer | `Cache Enabler by KeyCDN` comment | `X-Cache-Handler` header |
|-------|-----------------------------------|--------------------------|
| nginx sent the cache file | Yes, ending in the file name, e.g. `(https-index.html)` | None |
| Cache Enabler sent its copy from PHP (e.g. a mobile visitor) | Yes, e.g. `(https-index-mobile.html)` | `cache-enabler-engine` |
| WordPress rendered the page | No | None |

The cache files are in `/home/nginx/domains/domain.com/public/wp-content/cache/cache-enabler/domain.com/`.
Each cached page has a `.html` file and its `.html.gz` copy.

## Clear the cache

Cache Enabler clears the site's cache when a post, page, comment or plugin changes, including
changes made through WP-CLI and the REST API. To clear it yourself, run what the daily cron job
runs:

```bash
rm -rf /home/nginx/domains/domain.com/public/wp-content/cache/cache-enabler/*
```

After changing a Cache Enabler setting, reload the site's PHP-FPM service before testing.
Cache Enabler keeps its settings in a PHP file that OPcache holds for up to 180 seconds.

## Let a page that sets a cookie be cached

The mu-plugin skips any page whose response sets a cookie. If a cookie is the same for every
visitor, such as a consent banner's, you can let those pages be cached with the
`cmwp_ce_set_cookie_bypass` filter. Put it in a mu-plugin of your own, because
`wpcache migrate` rewrites `cmwp-cache-enabler.php`:

```php
<?php
// wp-content/mu-plugins/cmwp-cache-cookies.php
add_filter( 'cmwp_ce_set_cookie_bypass', function ( $bypass, $header ) {
	// example_cookie is the same for every visitor: use your cookie's name
	if ( 0 === stripos( $header, 'Set-Cookie: example_cookie=' ) ) {
		return false;
	}
	return $bypass;
}, 10, 2 );
```

A page served from the cache has no `Set-Cookie` header, so visitors who get the cached copy
don't receive that cookie.

## Existing sites and servers

The 141.00beta01 Cache Enabler changes apply to new sites only, with one exception. When `centmin.sh` or
`centmin-cli.sh` starts, it checks the shared query maps `wpcacheenabler_map.conf` and
`wpfastcgi_cache_map.conf`:

- A map that still holds only Centmin Mod's own entries is replaced with the current map, which
  matches tracking-only queries. The old file is saved in
  `/root/centminlogs/wp-query-maps-DATE/`, and nginx is reloaded after `nginx -t` passes.
- A map you have edited is left as it is, with a note on the console.

```
updated the $q_ignorearg map in /usr/local/nginx/conf/wpcacheenabler_map.conf, backup in /root/centminlogs/wp-query-maps-061226-144847
/usr/local/nginx/conf/wpfastcgi_cache_map.conf: customised $wpfcgi_ignorearg map left unchanged, see the map menu 22 writes in /usr/local/src/centminmod/inc/wpsetup.inc
```

This fixes existing sites where a search such as `/?s=refund` (it contains `ref`) got the
cached home page. Everything else on an existing site stays as it is (its Cache Enabler version,
settings and nginx include) until you run `wpcache migrate`.

## Move a site to the latest Cache Enabler

`centmin-cli.sh wpcache migrate` updates a menu 22 site on Cache Enabler older than 1.8.17 to the
latest release and gives it what a new 141.00beta01 site gets: the settings above, the mu-plugin,
the current nginx include and `open_file_cache off;`. A site already on 1.8.17 or newer keeps its
version. The site keeps its own post, path and cookie exclusions, expiry, minify and WebP
settings; its query string exclusion is replaced with menu 22's. It also repairs:

- a site already on Cache Enabler 1.5 or newer that menu 22 set up with the old setting names;
- a new site whose Cache Enabler setup failed, as described in
  [Which Cache Enabler version](#which-cache-enabler-version).

Start with a dry run. It shows what it found and what it would change, and changes nothing:

```bash
centmin-cli.sh wpcache migrate domain.com --dry-run
```

```
wpcache: site: domain.com, WordPress in /home/nginx/domains/domain.com/public, home https://domain.com
wpcache: Cache Enabler 1.4.9 (active), PHP-FPM php-fpm, mobile visitors skip the page cache
wpcache: would back up the site's Cache Enabler files, wp-config.php, vhosts, include and options to /root/centminlogs/wpcache/domain.com-DATE
wpcache: would rewrite /usr/local/nginx/conf/wpincludes/domain.com/wpcacheenabler_domain.com.conf (query string checks before the mobile and POST checks) and turn off open_file_cache in location / of /usr/local/nginx/conf/conf.d/domain.com.conf /usr/local/nginx/conf/conf.d/domain.com.ssl.conf
wpcache: would remove Cache Enabler from the Block Specific Plugin Updates list
wpcache: would update Cache Enabler 1.4.9 to the latest version from WordPress.org
wpcache: would set compress_cache 0, mobile_cache 1, the clear_site_cache_on_* settings and excluded_query_strings, add wp-content/mu-plugins/cmwp-cache-enabler.php, reload php-fpm and nginx, and clear the page cache
wpcache: dry run: nothing was changed
```

Then run it:

```bash
centmin-cli.sh wpcache migrate domain.com
```

What it does, in order:

1. Checks that the site is a menu 22 Cache Enabler site: the Cache Enabler include and
   `try_files` line are active in its vhosts, and Cache Enabler is installed. It refuses a
   multisite install, or a site whose `wp_updater_domain.com.sh` is running.
2. Takes a per-site lock that the site's WordPress updater also takes, so the two never run at
   once.
3. Backs up the Cache Enabler plugin, drop-in and settings, `wp-config.php`, the vhosts, the
   include and the options to `/root/centminlogs/wpcache/domain.com-DATE/` (mode 0700). The
   `include.diff` file there shows how the include changed, so you can re-apply any edits of
   your own.
4. Rewrites the include, adds `open_file_cache off;` and runs `nginx -t`.
5. Removes Cache Enabler from the Block Specific Plugin Updates list, and deactivates that plugin
   if nothing else is on its list.
6. Updates Cache Enabler when it is older than 1.8.17, then loads one page of the site and checks
   that Cache Enabler has upgraded its settings and written its drop-in.
7. Applies the settings, writes the mu-plugin, and adds the lock to the site's WordPress updater.
8. Reloads the site's PHP-FPM service (its PHP-FPM slot if it has one), clears the cache, reloads
   nginx and checks the result:

```
wpcache: domain.com now runs Cache Enabler 1.8.17
wpcache: PASS: nginx serves the cached home page
wpcache: PASS: /home/nginx/domains/domain.com/public/wp-content/cache/cache-enabler/domain.com/https-index.html.gz matches /home/nginx/domains/domain.com/public/wp-content/cache/cache-enabler/domain.com/https-index.html
wpcache: PASS: a search request goes to PHP
wpcache: to undo: centmin-cli.sh wpcache restore domain.com /root/centminlogs/wpcache/domain.com-DATE
```

If a step from 4 to 8 fails, it puts back everything it changed and exits with status 1. A
`WARN` from the final checks leaves the migration in place for you to look at.

To undo a migration later:

```bash
centmin-cli.sh wpcache restore domain.com /root/centminlogs/wpcache/domain.com-DATE
```

Restore puts back the files, options and plugin states saved in that backup, and refuses a
backup made for another site. Each run's output is also in
`/root/centminlogs/centminmod_*_wpcache.log`. The backup holds `wp-config.php`, so remove the
backup directory when you no longer need it.

## How 141.00beta01 differs from 140.00beta01 and 132.00stable

140.00beta01 and 132.00stable have the same menu 22 Cache Enabler code.

| | 141.00beta01 | 140.00beta01 and 132.00stable |
|---|---|---|
| Default Cache Enabler | Latest from WordPress.org (`CACHE_ENABLER_LEGACY_CACHE='n'`) | 1.4.9, blocked from updates (`CACHE_ENABLER_LEGACY_CACHE='y'`) |
| Choosing the version | `nvwp -c cacheenabler` or `-c cacheenabler-legacy`, or the setting | The setting only |
| Setup without prompts | `nvwp` and `centmin-cli.sh addwpvhost` run menu 22 from options and `CMWP_*` variables | Menu 22 asks its questions, also when run as `centmin-cli.sh addwpvhost`. `tools/nvwp.sh` is a separate script with only `-d`, `-s` and `-u` options |
| Pages that set a cookie | Not cached (mu-plugin) | 1.4.9 caches them, so a per-visitor value printed in the page goes to later visitors |
| CVE-2026-19253 | Fixed (1.8.17) | Not fixed in 1.4.9 |
| Settings with `CACHE_ENABLER_LEGACY_CACHE='n'` | 1.8 names, each checked. On a failure the site runs uncached and menu 22 prints the repair command | Older names: the three `clear_complete_cache_on_*` settings fail unchecked, and `cache_expiry_time 7` has no effect without `cache_expires`. `compress_cache 1` makes browser requests write only the `.gz` file, which nginx doesn't look for |
| `.gz` copies | Written by the mu-plugin beside each `.html` | 1.4.9 writes `.html` and `.gz` together |
| nginx query map | The cached page only when every parameter is a tracking parameter. Existing maps are updated when centmin.sh starts | A tracking word anywhere in the query: `/?s=refund` (contains `ref`) or `/?s=utm` gets the cached home page |
| Cache Enabler query setting | A query with any parameter outside the tracking list isn't cached | 1.4.9 skips a query unless every parameter matches its `incl_parameters` setting. With 1.8 (`CACHE_ENABLER_LEGACY_CACHE='n'`), Cache Enabler's default checks only the first parameter, so `/?utm_source=x&page=2` is saved as the page for `/`. `WPCLI_CE_QUERYSTRING_INCLUDED='y'` sets `/^s=.+$/`, so any query but a search is saved as the bare path's page |
| nginx include order | Query string checks, then mobile and POST checks | Mobile and POST checks first. A tracking-only query then resets them: a mobile visitor to `/?utm_source=x` gets the desktop file, and a POST gets 405 |
| `open_file_cache` | Off in `location /` of Cache Enabler vhosts | Server default (`open_file_cache_valid 120s`): a cleared page can be sent for up to 2 minutes |
| Mobile visitors (default) | Cache Enabler's own `-mobile` copy | Sent to PHP, where 1.4.9, which doesn't check the user agent, serves the desktop copy. A mobile visitor's render can become the copy that nginx sends to desktop visitors |
| fastcgi_cache 302 redirect | Only for tracking-only queries | For any query containing a tracking word, dropping the whole query (`/?s=utm` goes to `/`) |
| WordPress updater and Cache Enabler | Per-site lock shared with `wpcache migrate` | No lock |
| Moving a site to the latest Cache Enabler | `centmin-cli.sh wpcache migrate` and `wpcache restore` | By hand |

## Benchmarks

h2load over loopback HTTPS, cached home page with gzip (13.4 KB `.gz`), `-n 100000 -c 64 -m 10
-t 4`, three runs each, on a Xeon E-2288G (8 cores, 16 threads) with AlmaLinux 10 and nginx
1.31.10, 2026-12-06:

| Test | Median req/s | Runs |
|------|--------------|------|
| Cache Enabler 1.4.9 (its own `.gz`) | 101,105 | 91,875 / 101,105 / 107,100 |
| Latest Cache Enabler 1.8.17 with the mu-plugin's `.gz` | 110,720 | 122,230 / 110,320 / 110,720 |
| Latest, `open_file_cache off;` (menu 22) | 125,952 | 102,201 / 128,237 / 125,952 |
| Latest, `open_file_cache` on | 126,977 | 126,977 / 122,123 / 131,601 |

In every row nginx sends a static file. The latest Cache Enabler was no slower than 1.4.9. Rows 2
and 3 are the same site and configuration measured at different times, and they ranged from
102,201 to 128,237 req/s, so differences of this size are run-to-run variation. Turning off
`open_file_cache` in `location /` showed no measurable cost. Every row except the last ran with
`open_file_cache off;`.

## Settings reference

| Setting (`/etc/centminmod/custom_config.inc`) | 141.00beta01 default | Meaning |
|------------------------------------------------|----------------------|---------|
| `CACHE_ENABLER_LEGACY_CACHE` | `n` | `y` = menu 22's Cache Enabler choice installs 1.4.9 |
| `WPCLI_CE_QUERYSTRING_INCLUDED` | `n` | No longer used: tracking-only queries are always cached. `y` only prints a notice |

| Variable (`nvwp`, `centmin-cli.sh addwpvhost`) | Meaning |
|------------------------------------------------|---------|
| `CMWP_CACHE` / `nvwp -c` | `cacheenabler`, `cacheenabler-legacy`, `supercache`, `redis` or `fastcgicache` |
| `CMWP_EXCLUDE_MOBILE` | `y` (default) = mobile and tablet visitors skip nginx's cache file |
| `CMWP_SUBDIR` | Install WordPress in a subdirectory, e.g. `blog` |
| `WP_PHPSLOT` / `nvwp -p` | PHP-FPM slot for the site |

## Troubleshooting

**nginx never serves the cache file.** Check, in this order:

- Send `Accept: text/html` when testing with curl. Cache Enabler doesn't cache other requests.
- The first page load of a new site may not be cached: Cache Enabler writes its settings file on
  that load. Load the page twice more.
- Check that the include and `try_files` lines are active in both vhost files:
  `grep -nE 'wpcacheenabler_|cache_enabler_uri' /usr/local/nginx/conf/conf.d/domain.com*.conf`.
- Check that Cache Enabler is active: `wp plugin list --allow-root` in the site's directory.

**WP-CLI fails with "FTP hostname is required" after a Cache Enabler update.** Cache Enabler
converts its settings on the first WordPress load after a version change. WP-CLI running as root,
on files that nginx owns, makes WordPress choose the FTP method for that file write. Load a page
of the site once through WordPress and the error stops. Add a query string so nginx can't answer
from a cache file: `curl -s -o /dev/null 'https://domain.com/?ce-convert=1'`. `wpcache migrate`
avoids it by running WP-CLI with WordPress's direct file method.

**Plugin updates from the WordPress dashboard can fail after WP-CLI ran as root.** WP-CLI run as
root can leave root-owned folders, such as `wp-content/upgrade-temp-backup`, that the dashboard's
updater, which runs as nginx, can't change. Give them back to nginx:

```bash
chown -R nginx:nginx /home/nginx/domains/domain.com/public/wp-content
```

The site's WordPress updater does the same every 8 hours.

**`wpcache migrate` refuses to run.** The message names the reason. Common ones:

- the site's updater is running (wait for it to finish);
- the include or `try_files` line was edited or commented out (the site isn't served by
  Cache Enabler, so there is nothing to migrate);
- the vhosts include more than one PHP-FPM slot's config.

**A page shows a stale version.** Check whether it came from the cache
([Check which layer served a page](#check-which-layer-served-a-page)), then
[clear the cache](#clear-the-cache). Cache Enabler only clears pages when WordPress saves a change.
A change made directly in the database (for example by an import tool) waits for the 6-hour
expiry or the daily clear.
