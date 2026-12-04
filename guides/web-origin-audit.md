# Audit a web origin

Use this report to review how one Centmin Mod Nginx vhost obtains visitor addresses, whether its HTTPS listeners require a client certificate, and which standard web ports appear in CSF's local configuration. Run it from the Centmin Mod checkout with Python 3.6 or newer. It needs read access to the configuration. Supply the hostname and the deployment mode you expect.

```bash
python3 tools/web-origin-audit.py --vhost forum.example --mode proxy-only
```

Choose `proxy-only` for an origin intended to receive Cloudflare traffic, `direct/mixed` for a direct site or one that also accepts direct traffic, and `tunnel` for a Cloudflare Tunnel origin. The mode describes operator intent. The report does not discover your Cloudflare settings.

## Evidence sources

On a host, the command reads the absolute configuration path reported by `/usr/local/sbin/nginx -V`. It reads that main file and follows relevant includes on disk, resolving relative paths from the main configuration directory. It also reads the four ingress port lists from `/etc/csf/csf.conf` when available. It makes no HTTP requests, DNS lookups, firewall queries, certificate changes or service calls. It does not invoke `tools/csfcf.sh` or the loopback request in `tools/fail2ban.sh realip check`.

If the master uses an alternate configuration (`-c`) or you want to inspect a particular configuration test, supply the **complete stdout from a successful test of that configuration**. Check its diagnostics separately for conflicts. Treat the original dump as sensitive. The audit reads each include from the supplied dump only. In dump mode, supply a CSF fixture explicitly to include firewall information.

```bash
python3 tools/web-origin-audit.py --vhost forum.example --mode proxy-only \
  --nginx-dump /private/review/nginx-T.txt \
  --csf-config /private/review/csf.conf \
  --cf-snapshot /private/review/cloudflare-cidrs.txt --json
```

A local configuration read and a saved dump both describe files. Workers may still be serving a previous successful reload. The audit never runs `nginx -T` itself because even a configuration test can open logs, bind sockets or create temporary directories. Files can change during a host read. Use a complete snapshot from a known revision when comparing runs.

The optional CIDR snapshot starts with a calendar date followed by IPv4 and IPv6 networks, one per line. Empty lines and full-line comments after the date are accepted. Obtain and date your own snapshot from [Cloudflare's published IP ranges](https://www.cloudflare.com/ips/). This abbreviated **synthetic** example uses documentation addresses.

```text
# date: 2026-12-04
192.0.2.0/24
2001:db8::/32
```

## Reading the findings

- **Vhost and listeners.** The tool matches literal DNS names case-insensitively, including the exact-name part of Nginx’s leading-dot shorthand. It lists each matching HTTP server block, its explicit TCP or QUIC listener, and its loopback, Unix-socket or non-loopback binding. Server and location numbers identify blocks in traversal order without disclosing location strings. Other blocks with a nonlocal or unresolved binding are counted for manual review. Wildcard-only names, regex-only names, implicit listeners and unresolved addresses do not establish how a request is routed.
- **Real IP.** Read the header, recursion setting and trusted CIDRs together. In the stock Cloudflare setup, Nginx takes the last X-Forwarded-For address supplied by a trusted peer with recursion off. A server or location can replace its parent's trusted list while inheriting the header. Each changed location gets its own finding. If the server trusts any peers, Nginx may already have rewritten the address before selecting the location. In that case the location rows identify the earlier server scope and cannot establish a pass on their own. The unresolved-entry count is shared across both families because the audit never resolves hostnames. The recognized Unix-socket trust setting is reported separately. Custom header names are reported as `other`. These are configured values. The tool does not observe a request, establish who controls a trusted proxy or infer how that proxy rewrites headers.
- **Coverage.** IPv4 and IPv6 are compared separately. Equivalent subnet splits count as coverage. `missing_or_partial` lists expected networks with incomplete observed coverage, and `outside_snapshot` lists configured networks extending beyond the snapshot. An extra range may belong to a legitimate load balancer and needs review. Trust covering an entire address family, or every Unix socket, gets a warning even without a snapshot. A snapshot supplies evidence as of its stated date. Without one, coverage remains unknown. Tunnel connectors may be local or private, so the audit omits the Cloudflare edge CIDR comparison in tunnel mode.
- **Client certificates.** TLS is identified from the listener’s own `ssl` or `quic` option. A legacy `ssl on;` directive or TLS supplied by a different server on a shared socket leaves this listener’s TLS state unspecified. On an explicitly TLS-enabled listener, `ssl_verify_client on` means the configuration requires a client certificate. A proxy-only listener with `off`, `optional` or `optional_no_ca` gets a warning. Certificate ownership and Cloudflare edge settings require separate evidence. Shared Authenticated Origin Pulls identify the Cloudflare network. On the Tunnel path AOP is inapplicable. A non-loopback listener declared alongside a tunnel is a separate ingress candidate, even if it is bound to a private address. An unresolved binding leaves the candidate status unknown. Verify its actual path before changing it. [Cloudflare AOP documentation](https://developers.cloudflare.com/ssl/origin-configuration/authenticated-origin-pull/)
- **Firewall.** A CSF finding reports which of 80 and 443 appear in the named TCP or UDP port list. An empty list means neither was listed. A null value means the field could not be interpreted or read. This is independent of CSF activation, IPv6 enablement, custom allow/deny rules, active kernel rules, other firewall backends, provider ACLs and routing. A listed port or a non-loopback bind alone cannot establish public reachability.
- **Privacy.** The report emits numeric networks, listener addresses, policy values and fixed labels. It excludes raw configuration, paths from the input, certificate contents, custom header values, queries and request bodies. The report itself still describes network topology.

The parser understands ordinary Nginx directives, blocks, quoted values, literal includes and `*` or `?` globs in an include's filename. Missing literal includes, ambiguous duplicate matching sockets and unsupported include forms yield `unknown`. The tool only evaluates the HTTP, server and location settings described above. It does not validate an entire Nginx configuration, resolve default-vhost or TLS/SNI routing, inspect stream proxying, or interpret module-specific programs.

## Automation

Use `--json` for the same findings as the plain, non-ANSI report. Select by `scope`, `check` and `status`. An individual `pass` means that the named check succeeded. For example, a passing CSF field means the port list was parsed. `warning` calls for review, `unknown` records insufficient evidence, and `not_applicable` identifies a check outside the declared mode. There is no overall security grade. Exit 0 means a diagnostic report was produced, including reports with unknowns or warnings. Invalid command-line arguments exit 2. Consumers should check the findings they depend on.

## Before changing ingress

1. Inventory DNS-only co-tenants, default vhosts, alternate listeners and the HTTP path used before HTTPS redirection.
2. Check both address families, HTTP/3 UDP where enabled, provider firewalls and the upstream route. Confirm any additional proxy updates forwarding headers as expected.
3. Identify the certificate authority the origin trusts and verify the zone or hostname configuration separately if ownership matters.
4. Account for ACME issuance and renewal, health monitors, administrative access and a tested recovery path before any separate lockdown rollout.

Running this tool requires no enable, reload or rollback step. Its output is a starting point for a separately reviewed configuration change.
