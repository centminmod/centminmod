#!/usr/bin/env python3
"""Check the observer with a disposable Nginx and a synthetic front controller."""

import http.client
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
from threading import Thread
import time


ROOT = Path(__file__).resolve().parents[1]
EXAMPLES = ROOT / "config/nginx/examples"
HTTP_EXAMPLE = (EXAMPLES / "xenforo-search-observer-http.conf.example").read_text()
SERVER_EXAMPLE = (EXAMPLES / "xenforo-search-observer-server.conf.example").read_text()
QUERY_MARKER = "synthetic-query-marker"
COOKIE_MARKER = "synthetic-cookie-marker"
TOKEN_MARKER = "synthetic-token-marker"


class FrontController(BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.end_headers()
        self.wfile.write("{} {}".format(self.command, self.path.split("?", 1)[0]).encode())

    do_POST = do_GET

    def log_message(self, *_args):
        pass


def available_port():
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        return listener.getsockname()[1]


def write_config(directory, port, upstream, enabled):
    http_includes = []
    servers = []
    conf_d = directory / "conf.d"
    conf_d.mkdir(exist_ok=True)
    for name, prefix in (("forum", ""), ("other", "/community")):
        observer_include = ""
        if enabled:
            zone = "cmm_xf_search" if name == "forum" else "cmm_xf_search_" + name
            http_path = directory / (name + "-http.conf")
            server_path = directory / (name + "-server.conf")
            http_path.write_text(HTTP_EXAMPLE.replace("cmm_xf_search", zone)
                                 .replace("~^/", "~^" + prefix + "/"))
            log = directory / (name + "-observer.json")
            server_path.write_text(SERVER_EXAMPLE.replace("cmm_xf_search", zone).replace(
                "/home/nginx/domains/forum.example/log/xenforo-search-observer.json", str(log)))
            http_includes.append("include {};".format(http_path))
            observer_include = "include {};".format(server_path)
        servers.append("""
    server {{
        listen 127.0.0.1:{port};
        server_name {name}.example;
        root {directory};
        access_log {directory}/{name}-access.log regular;
        {observer_include}
        location / {{
            try_files $uri $uri/ {prefix}/index.php?$uri&$args;
        }}
        location = {prefix}/index.php {{
            proxy_pass http://127.0.0.1:{upstream};
        }}
        location = /login-enforced {{
            limit_req zone=existing;
            limit_req_dry_run off;
            limit_req_log_level error;
            limit_req_status 429;
            proxy_pass http://127.0.0.1:{upstream};
        }}
    }}
""".format(**locals()))
    servers.append("""
    server {{
        listen 127.0.0.1:{port};
        server_name neighbor.example;
        limit_req zone=neighbor;
        limit_req_status 429;
        location / {{
            proxy_pass http://127.0.0.1:{upstream};
        }}
    }}
""".format(port=port, upstream=upstream))
    (conf_d / "vhosts.conf").write_text("".join(servers))
    config = directory / "nginx.conf"
    config.write_text("""
daemon off;
master_process off;
pid {directory}/nginx.pid;
error_log {directory}/error.log warn;
events {{}}
http {{
    client_body_temp_path {directory}/client_body;
    proxy_temp_path {directory}/proxy;
    fastcgi_temp_path {directory}/fastcgi;
    uwsgi_temp_path {directory}/uwsgi;
    scgi_temp_path {directory}/scgi;
    log_format regular '$server_name $status';
    access_log {directory}/default-access.log regular;
    set_real_ip_from 127.0.0.4;
    real_ip_header X-Forwarded-For;
    limit_req_zone $binary_remote_addr zone=existing:1m rate=1r/m;
    limit_req_zone $binary_remote_addr zone=neighbor:1m rate=1r/m;
{http_includes}    include {directory}/conf.d/*.conf;
}}
""".format(directory=directory, http_includes="".join("    " + line + "\n" for line in http_includes)))
    return config


def request(port, path, peer="127.0.0.2", vhost="forum", forwarded=None, method="GET"):
    headers = {
        "Host": vhost + ".example",
        "Cookie": "xf_user=" + COOKIE_MARKER,
        "Authorization": "Bearer " + TOKEN_MARKER,
    }
    if forwarded:
        headers["X-Forwarded-For"] = forwarded
    connection = http.client.HTTPConnection(
        "127.0.0.1", port, timeout=3, source_address=(peer, 0))
    try:
        connection.request(method, path, headers=headers)
        response = connection.getresponse()
        return response.status, response.read().decode()
    finally:
        connection.close()


def start_nginx(command, directory, port):
    subprocess.run(command + ["-t"], check=True)
    with (directory / "startup.log").open("ab") as log:
        process = subprocess.Popen(command, stdout=log, stderr=log)
    try:
        for _ in range(100):
            if process.poll() is not None:
                break
            try:
                with socket.create_connection(("127.0.0.1", port), timeout=0.1):
                    return process
            except OSError:
                time.sleep(0.02)
        raise RuntimeError("Nginx did not start: " + (directory / "startup.log").read_text())
    except BaseException:
        stop_nginx(process)
        raise


def stop_nginx(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def read_events(directory, host):
    return [json.loads(line) for line in (directory / (host + "-observer.json")).read_text().splitlines()]


def check_observer(nginx, directory, upstream):
    (directory / "logs").mkdir()
    (directory / "asset.txt").write_text("static content")
    port = available_port()
    config = write_config(directory, port, upstream, enabled=False)
    vhosts = directory / "conf.d/vhosts.conf"
    command = [nginx, "-p", str(directory) + "/", "-c", str(config)]
    plain_search = "/search/search?keywords=" + QUERY_MARKER
    query_search = "/index.php?search/search&keywords=" + QUERY_MARKER
    unrelated = ("/threads/search.1/?q=search", "/asset.txt?search/", "/searching/",
                 "/search&suffix", "/index.php?threads/example/&q=search/",
                 "/login/", "/attachments/upload")
    process = start_nginx(command, directory, port)
    try:
        baseline = [request(port, path) for path in (plain_search, query_search) + unrelated]
        assert baseline[:2] == [(200, "GET /index.php")] * 2, baseline
        assert baseline[3] == (200, "static content"), baseline
        assert request(port, "/login-enforced", peer="127.0.0.5")[0] == 200
        assert request(port, "/login-enforced", peer="127.0.0.5")[0] == 429
        assert request(port, "/search/", vhost="neighbor")[0] == 200
        assert request(port, "/search/", vhost="neighbor")[0] == 429
        assert not list(directory.glob("*-observer.json"))
    finally:
        stop_nginx(process)

    disabled = config.read_text()
    disabled_vhosts = vhosts.read_text()
    write_config(directory, port, upstream, enabled=True)
    process = start_nginx(command, directory, port)
    try:
        assert [request(port, path) for path in (plain_search, query_search) + unrelated] == baseline
        assert request(port, query_search, forwarded="192.0.2.77", method="POST") == (200, "POST /index.php")
        assert request(port, plain_search, peer="127.0.0.3") == baseline[0]
        for ip in ("192.0.2.10", "2001:db8::10", "192.0.2.10"):
            assert request(port, plain_search, peer="127.0.0.4", forwarded=ip) == baseline[0]
        assert request(port, "/community/index.php?search/", vhost="other") == (
            200, "GET /community/index.php")
        assert request(port, "/community/search/", vhost="other") == (200, "GET /community/index.php")
        request(port, "/search/?keywords=outside-prefix", vhost="other")
        assert request(port, "/login-enforced", peer="127.0.0.5")[0] == 200
        assert request(port, "/login-enforced", peer="127.0.0.5")[0] == 429
        assert request(port, "/search/", vhost="neighbor")[0] == 200
        assert request(port, "/search/", vhost="neighbor")[0] == 429

        events = read_events(directory, "forum")
        assert [event["limit_req_status"] for event in events] == [
            "PASSED", "DELAYED_DRY_RUN", "REJECTED_DRY_RUN", "PASSED",
            "PASSED", "PASSED", "DELAYED_DRY_RUN",
        ], events
        assert events[2]["method"] == "POST", events[2]
        assert all(event["route"] == "xenforo_search" and event["status"] == "200"
                   and event["vhost"] == "forum.example" for event in events), events
        other = read_events(directory, "other")
        assert [event["limit_req_status"] for event in other] == ["PASSED", "DELAYED_DRY_RUN"], other
        assert all(event["vhost"] == "other.example" and event["route"] == "xenforo_search"
                   for event in other), other
        assert "forum.example 429" in (directory / "forum-access.log").read_text()
        errors = (directory / "error.log").read_text()
        assert errors.count('by zone "existing"') == 2, errors
        assert errors.count('by zone "neighbor"') == 2, errors
        for log in list(directory.rglob("*.log")) + list(directory.rglob("*.json")):
            for marker in (QUERY_MARKER, COOKIE_MARKER, TOKEN_MARKER):
                assert marker not in log.read_text(), (log.name, marker)
    finally:
        stop_nginx(process)

    for name in ("forum", "other"):
        vhosts.write_text(vhosts.read_text().replace(
            "include {}/{}-server.conf;".format(directory, name), ""))
    http_config = config.read_text()
    for name in ("forum", "other"):
        http_config = http_config.replace("    include {}/{}-http.conf;\n".format(directory, name), "")
    config.write_text(http_config)
    assert config.read_text() == disabled
    assert vhosts.read_text() == disabled_vhosts
    logged_before_rollback = read_events(directory, "forum")
    process = start_nginx(command, directory, port)
    try:
        assert request(port, plain_search) == baseline[0]
        assert request(port, query_search) == baseline[1]
        assert read_events(directory, "forum") == logged_before_rollback
    finally:
        stop_nginx(process)
    print("PASS: XenForo observer routes, dry run, client and vhost isolation, logs, and rollback")


def main():
    nginx = os.environ.get("NGINX_BIN") or shutil.which("nginx")
    if not nginx:
        print("SKIP: XenForo observer fixture requires Nginx")
        return 77
    if not __debug__:
        raise RuntimeError("Run this fixture with Python assertions enabled")
    subprocess.run([nginx, "-v"], check=True)
    with HTTPServer(("127.0.0.1", 0), FrontController) as upstream:
        worker = Thread(target=upstream.serve_forever, daemon=True)
        worker.start()
        try:
            with tempfile.TemporaryDirectory(prefix="cmm-xf-observer-") as temporary:
                check_observer(nginx, Path(temporary), upstream.server_port)
        finally:
            upstream.shutdown()
            worker.join()
    return 0


if __name__ == "__main__":
    sys.exit(main())
