# Centmin Mod User Guides

Practical guides for common Centmin Mod configurations and workflows.

---

## Quick Navigation

| Guide | Category | Created | Updated |
|-------|----------|---------|---------|
| [SSL Certificate Multi-Server Setup](ssl-letsencrypt-multi-server.md) | SSL & HTTPS | 2026-01-31 | 2026-01-31 |
| [Nginx Docker Reverse Proxy](nginx-docker-reverse-proxy.md) | Nginx & Docker | 2026-01-31 | 2026-01-31 |
| [Nginx Modules in 141.00beta01](nginx-141-modules.md) | Nginx | 2026-11-09 | 2026-12-24 |
| [AI Crawler Maps for Nginx](nginx-ai-crawlers.md) | Nginx & Bots | 2026-11-09 | 2026-11-09 |
| [Anubis Bot Challenge for Nginx](nginx-anubis.md) | Nginx & Bots | 2026-11-09 | 2026-12-26 |
| [MCP / SSE / LLM Reverse Proxy](nginx-mcp-proxy.md) | Nginx & AI | 2026-11-09 | 2026-11-09 |
| [XenForo Guest Page Cache](xenforo-guest-page-cache.md) | Nginx & XenForo | 2026-11-19 | 2026-11-19 |
| [Multiple PHP-FPM Versions (PHP-FPM Slots)](php-fpm-multi-version.md) | PHP | 2026-11-29 | 2026-12-01 |
| [fail2ban for Nginx with nftables Bans](fail2ban-nginx.md) | Security & Nginx | 2026-11-30 | 2026-12-01 |
| [Post-Quantum TLS behind Cloudflare](cloudflare-post-quantum-origin.md) | SSL & Cloudflare | 2026-12-01 | 2026-12-04 |
| [Read-only web origin audit](web-origin-audit.md) | Security & Nginx | 2026-12-04 | 2026-12-04 |
| [XenForo search observer](xenforo-search-observer.md) | Security & Nginx | 2026-12-04 | 2026-12-04 |
| [WordPress Full Page Cache with Cache Enabler](wordpress-cache-enabler.md) | WordPress & Nginx | 2026-12-07 | 2026-12-07 |
| [Whole-Server Backup and Server Consolidation](server-backup-consolidation.md) | Backup & Migration | 2026-12-23 | 2026-12-23 |

---

## Guide Details

### SSL Certificate Multi-Server Setup

**File:** [ssl-letsencrypt-multi-server.md](ssl-letsencrypt-multi-server.md)

Run the same domain with valid Let's Encrypt SSL certificates on multiple Centmin Mod servers.

**Use cases covered:**
- Server migration (move site from old server to new server)
- Load balancing / high availability (multiple servers, same domain)
- Staging/testing (test on new server before DNS switch)
- Disaster recovery (backup server ready to take over)

**Topics include:**
- Decision tree for choosing the right certificate method
- Cloudflare DNS API validation setup for multi-server environments
- Certificate transfer between servers
- Using `reissue-only` vs `issue` commands
- Staging workflow with hosts file testing
- Troubleshooting certificate validation failures

---

### Nginx Docker Reverse Proxy

**File:** [nginx-docker-reverse-proxy.md](nginx-docker-reverse-proxy.md)

Configure Centmin Mod nginx as a reverse proxy for Docker containers.

**Use cases covered:**
- Running Docker applications (Fider, Grafana, Mattermost, etc.) behind nginx
- SSL/TLS termination for containerized apps
- WebSocket support for real-time applications
- CSF firewall integration with Docker

**Topics include:**
- Docker network architecture and port mapping best practices
- Essential proxy headers configuration
- WebSocket support setup
- Step-by-step Fider application example
- CSF firewall configuration for Docker (docker.sh csf-setup)
- Generic nginx reverse proxy templates
- Common Docker applications configuration (Node.js, Django, Grafana, Mattermost)
- Troubleshooting 502/504 errors, connection issues, and SSL problems

---

### Nginx Modules in 141.00beta01

**File:** [nginx-141-modules.md](nginx-141-modules.md)

What changed for nginx modules in Centmin Mod 141.00beta01, and how to turn on the new optional modules.

**Use cases covered:**
- Picking up the module security updates (njs, ngx_cache_purge, Angie, freenginx, ModSecurity)
- Running JavaScript on the QuickJS engine with njs
- JWT authentication, key-value lookups and Redis-backed rate limiting in nginx
- Prometheus metrics, JA4 fingerprints and other Lua libraries
- OpenTelemetry tracing and HTTP-FLV live streaming

**Topics include:**
- Turning optional modules on and off with custom_config.inc and a menu 4 rebuild
- Checking a build with nginx -V and dynamic-modules.conf
- The JSON module and Angie ACME client, both on by default
- Example configs for each optional module
- Moving off the deprecated sticky and JA3 modules
- Upgrade notes for existing servers

---

### AI Crawler Maps for Nginx

**File:** [nginx-ai-crawlers.md](nginx-ai-crawlers.md)

Sort AI crawlers by what they do, then rate limit or block each kind separately with tools/nginx-aicrawlers.sh and botlimit.conf.

**Use cases covered:**
- Blocking AI training crawlers while allowing AI search and user-requested fetches
- Catching fake Googlebot and bingbot traffic from IPs outside their published ranges
- Keeping crawler IP lists current with a daily update

**Topics include:**
- Updating an older botlimit.conf
- dry-run, update, status and cron-install
- Per-category levels and vhost rate limit and block lines
- Settings and troubleshooting false matches and proxies

---

### Anubis Bot Challenge for Nginx

**File:** [nginx-anubis.md](nginx-anubis.md)

Protect a site from scrapers with an Anubis proof-of-work challenge, using addons/anubis.sh and nginx auth_request.

**Use cases covered:**
- Stopping scrapers that pretend to be browsers
- Protecting a whole site or chosen paths
- Exempting APIs, feeds and webhooks
- Running Anubis on a site behind Cloudflare

**Topics include:**
- Building nginx with auth_request
- Installing, checking status and uninstalling Anubis
- Counting challenges and denies per site from the Anubis log
- Adding the includes to a vhost, and what each page costs in checks
- What the default bot policy allows, challenges and denies
- Editing the bot policy and settings, including redirect domains and optional Go memory tuning
- Benchmarking a site that runs Anubis
- Troubleshooting 500 errors, challenge loops, Cloudflare and redirect errors, and location conflicts

---

### MCP / SSE / LLM Reverse Proxy

**File:** [nginx-mcp-proxy.md](nginx-mcp-proxy.md)

Put an MCP server, an SSE stream or a streaming LLM API behind nginx with the mcp_proxy.conf templates.

**Use cases covered:**
- Hosting a remote MCP server behind nginx with HTTPS
- Streaming LLM API responses without buffering
- Session affinity and load balancing for MCP and LLM backends

**Topics include:**
- The Origin allow list the MCP specification requires
- Upstream and location setup, and testing with curl
- Changing template settings safely
- Optional Mcp-Method and Mcp-Name header checks with the nginx JSON module
- Troubleshooting buffering, timeouts, 403 and 400 responses

---

### XenForo Guest Page Cache

**File:** [xenforo-guest-page-cache.md](xenforo-guest-page-cache.md)

Serve XenForo 2.3 pages to guests from a cache, with nginx's FastCGI cache or XenForo's own page cache.

**Use cases covered:**
- Keeping PHP-FPM free during floods of guest traffic
- Caching guest pages without serving them to logged-in members
- Choosing between nginx's cache (fastest) and XenForo's (per-visitor CSRF token)

**Topics include:**
- Measured requests/s for no cache, XenForo's page cache and the nginx cache
- Cache path, cookie and URL bypass maps, and the per-site include
- Checking HIT and BYPASS with curl, clearing and removing the cache
- XenForo's page cache with its own Redis context
- The shared CSRF token trade-off, and pitfalls such as turning off XenForo's gzip

---

### Multiple PHP-FPM Versions (PHP-FPM Slots)

**File:** [php-fpm-multi-version.md](php-fpm-multi-version.md)

Run extra PHP versions beside the main PHP, built by the same source compile as centmin.sh menu 5, and choose the PHP per site.

**Use cases covered:**
- An end-of-life PHP 7.4 or 8.0 for an older application next to PHP 8.5 for everything else
- Testing a site on a newer PHP before upgrading the main PHP
- New WordPress sites on a chosen PHP version through centmin.sh menu 22

**Topics include:**
- Supported PHP 7.2 to 8.6 versions per OS (EL8, EL9, EL10)
- `centmin-cli.sh phpslot` add, upgrade, list, switch, sync, ext and remove
- PECL and addon extensions in a slot (igbinary, redis, memcache, memcached, imagick, mailparse, imap (PHP 8.4+), timezonedb, mcrypt, mongodb, swoole, zopfli, brotli, lz4, lzf, zstd, ionCube)
- Switching a vhost or WordPress site to a slot and back
- Menu 22 slot choice and `WP_PHPSLOT`
- Per-slot php.ini settings, OpenSSL and curl for PHP 7.4/8.0, reserved ports and library locks
- Keeping end-of-life slots patched, limitations and troubleshooting

---

### fail2ban for Nginx with nftables Bans

**File:** [fail2ban-nginx.md](fail2ban-nginx.md)

Install and manage fail2ban with one setting (`FAIL2BAN_INSTALL='y'`). It bans IPs that nginx `limit_req` keeps rejecting, using nftables bans that work alongside CSF and survive `csf -r`.

**Use cases covered:**
- Banning bots that hammer WordPress `wp-login.php` and `xmlrpc.php` on Centmin Mod WordPress sites
- Rate-limit bans for your own `limit_req` locations
- Servers behind Cloudflare that need real visitor IPs in nginx logs
- Moving from the older centminmod-fail2ban source install

**Topics include:**
- `tools/fail2ban.sh` install, ensure, status, uninstall, `realip on|off|check` and `migrate --check`
- The managed jail settings, ban lengths and the ignore list (`FAIL2BAN_IGNOREIP`)
- Why the nginx-http-auth jail is left off
- Cloudflare real IP include, what a local ban does and does not stop for proxied sites
- CSF, firewalld and why nftables.service must stay disabled
- Checking, unbanning, overrides and troubleshooting

---

### Post-Quantum TLS behind Cloudflare

**File:** [cloudflare-post-quantum-origin.md](cloudflare-post-quantum-origin.md)

Use post-quantum (hybrid ML-KEM, `X25519MLKEM768`) key exchange between Cloudflare and your Centmin Mod nginx origin. Replaces the 2023 BoringSSL blog post.

**Use cases covered:**
- Sites proxied through Cloudflare that want post-quantum protection on the Cloudflare to origin leg
- Servers on EL8, EL9 or EL10, with the system OpenSSL or AWS-LC
- Servers that followed the 2023 BoringSSL / `X25519Kyber768Draft00` instructions

**Topics include:**
- What each OS needs: nothing on EL10.1+ with the system OpenSSL and default crypto policy, enabling the groups on EL9.7+ (the `NGINX_PQ_GROUPS` setting, or by hand), AWS-LC on EL8
- Checking a server with `openssl s_client`
- Removing old `ssl_ecdh_curve` settings that now break `nginx -t` or lock out P-256 clients
- Cloudflare's Automatic key exchange, the Post-quantum hybrid compliance option and zones with several origins
- Checking the Cloudflare to origin key exchange with a temporary check page, the JSON access log or Logpush
- Troubleshooting

---

### WordPress Full Page Cache with Cache Enabler

**File:** [wordpress-cache-enabler.md](wordpress-cache-enabler.md)

How centmin.sh menu 22 sets up Cache Enabler in 141.00beta01, so nginx sends cached WordPress pages without PHP, and how that differs from 140.00beta01 and 132.00stable.

**Use cases covered:**
- New WordPress sites with the latest Cache Enabler, from menu 22 or `nvwp`
- Moving existing sites on Cache Enabler older than 1.8.17 (1.4.9 to 1.8.16) to the latest Cache Enabler with `centmin-cli.sh wpcache migrate`
- Checking why a page was or wasn't served from the cache

**Topics include:**
- Latest Cache Enabler (default) versus 1.4.9 (`CACHE_ENABLER_LEGACY_CACHE='y'`, `nvwp -c cacheenabler-legacy`)
- The settings, mu-plugin (no caching of pages that set a cookie, `.gz` copies) and nginx include menu 22 writes
- Tracking-only query strings, mobile visitors and `open_file_cache`
- The query map update existing servers get when centmin.sh starts
- `wpcache migrate`, `--dry-run` and `wpcache restore`
- A 141.00beta01 versus 140.00beta01 and 132.00stable comparison table, benchmarks and troubleshooting

---

### Whole-Server Backup and Server Consolidation

**File:** [server-backup-consolidation.md](server-backup-consolidation.md)

Back up a whole server so it can be restored in one step, and merge the sites from several Centmin Mod servers onto one, using the centmin.sh menu 21 tools in 141.00beta01.

**Use cases covered:**
- Getting the same server back after a failure
- Moving a server to new hardware, a new IP or a newer OS
- Merging several Centmin Mod servers into one

**Topics include:**
- When to use a server image and when to use menu 21 backups
- Taking a consistent database copy before each image
- What to check after restoring to different hardware or a new IP
- Moving sites one at a time with native SQL backups, and switching DNS over
- Sizing the new server for the combined load
