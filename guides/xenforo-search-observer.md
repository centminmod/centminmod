# Observe XenForo search rate limits

This opt-in Nginx profile records which XenForo search requests would be delayed
or rejected at a candidate rate. Nginx continues processing those requests in
dry-run mode. Use the profile on one staging vhost first. Centmin Mod does not
install or enable the example includes during vhost creation or upgrades.

## Before enabling

- Use the web-origin audit and review the actual request path through your
  proxies. The accounting key is Nginx's effective client address. On a direct
  site that is the peer address. On a proxied site it must come from a verified
  real-IP configuration. Leave the observer disabled if you cannot distinguish
  visitors behind the proxy or establish who can supply the forwarded address.
- Review the effective configuration of the server and its locations,
  including HTTP-level settings and the final PHP location reached by
  `try_files`. Adding a server-level `limit_req` can replace inherited limits,
  and `limit_req_dry_run on` affects every limit in scopes that inherit it.
  Leave this profile disabled on vhosts with an existing HTTP-level limit
  that the server inherits, or a limit declared at server scope.
  Leave the observer disabled if it would replace a limit, switch an enforced
  limit into dry run, or fail to reach the search handler. Check that every
  location where the search key applies has effective `limit_req_dry_run on`,
  including any location reached by an internal redirect. A separate enforcing
  location needs its own limits, explicit `limit_req_dry_run off`, and its
  prior `limit_req_log_level` to preserve its behavior under an observing server.
  If its prior logging level was the Nginx default, set it to `error` there.
  Otherwise it can still enforce the limit while inheriting the observer's
  quieter logging level. Verify the response and the error-log entry before
  opting in.
- Leave the observer disabled if any location on either search route,
  including the final PHP handler, has a separate limiter that can apply to
  search. Nginx reports one limiter status per main request, including across
  internal redirects. A companion record alone cannot identify the zone that
  produced that status.
- Keep the vhost's effective error logs at `warn` or stricter, including the
  PHP location. Keep the example's `limit_req_log_level info` effective on
  search requests so those logs omit Nginx's dry-run messages, which can
  contain the original request line.
  Leave the profile disabled if the site needs verbose request logging at
  that scope. Existing access logs may already record request lines.

## Install the example includes

The files under `config/nginx/examples/` in the checkout are templates for
manual installation. Keep the existing vhost, PHP dispatcher, and access logs.

1. Copy `xenforo-search-observer-http.conf.example` to
   `/usr/local/nginx/conf/xenforo-search-observer-http.conf`. In `nginx.conf`,
   add its include at HTTP scope, **before** `include /usr/local/nginx/conf/conf.d/*.conf;`
   and any other include that loads the participating vhost. Nginx needs the
   companion log format defined before it reads an `access_log` that uses it.

   ```nginx
   include /usr/local/nginx/conf/xenforo-search-observer-http.conf;
   ```

   The two map patterns observe the canonical
   `/search/` and `/index.php?search/` routes, including their subroutes.
   For a XenForo install under `/community`, start both patterns with
   `~^/community/`. With custom XenForo route filters, check the actual
   search form and result URLs before adapting the maps. The patterns use the
   original, case-sensitive URI. The profile counts requests to the route,
   including forms and result pages for members and guests.
2. Copy `xenforo-search-observer-server.conf.example` to
   `/usr/local/nginx/conf/xenforo-search-observer-server.conf`, outside the
   HTTP wildcard, and set its log path to the selected vhost's log directory.
   Add a single server-level reference in the vhost that serves XenForo,
   alongside the current PHP include. Skip redirect-only server blocks.

   ```nginx
   include /usr/local/nginx/conf/xenforo-search-observer-server.conf;
   ```

   Keep the existing access logs alongside the companion log. Adding a
   server-level log replaces any access logs inherited from HTTP scope. If the
   server has no local logs, declare its previously inherited logs at server
   scope as well. If the final match has its own `access_log` settings, verify
   inheritance and retain those settings when adding the companion log. Leave
   the observer disabled on a vhost that intentionally disables logging for search.
3. Set `rate`, shared memory size, and `burst` for the trial. The example
   values are deliberately low so a local fixture can cross the threshold.
   If you opt in a second vhost, give its copy distinct map variable, zone,
   log format, and output names. Keep only one reference per active file.
4. Run `nginx -t`, then `ngxreload` after the configuration test passes.
   Repeat an enablement by editing the same files and keeping the same
   include. Verify a search request creates exactly one companion record.

## Read the results and disable

`PASSED` means the request fit the trial policy. `DELAYED_DRY_RUN` and
`REJECTED_DRY_RUN` indicate what the candidate policy would have done. The
HTTP status in the log is the actual response status. Requests outside the route
patterns produce no companion record. A companion record with a missing limiter
status means the route matched but the limiter did not account for the request.
Check the effective scope before drawing conclusions from the trial.

Compare the share of affected requests at ordinary and peak times with
upstream latency and PHP-FPM pressure. Shared addresses can represent many
people. The companion log contains no client IP, search term, or session data.
Restrict access and check that your rotation configuration explicitly covers
the companion JSON path before running a sustained trial. Set a retention
period for the collected records.

To disable, remove the server-level include and any site-specific companion
log reference first. Remove that vhost's HTTP include when its definitions
have no remaining references. Run `nginx -t` and `ngxreload`. Keep any collected
records only for the agreed retention period.

For local verification on Linux, run `python3 tools/test-xenforo-search-observer.py`
with Nginx available, or set `NGINX_BIN` to the binary to test. The fixture
uses a temporary configuration, loopback-only listeners, and a synthetic
front controller. It also runs through `tools/run-ci-tests.sh` on Linux
when Nginx is available.
