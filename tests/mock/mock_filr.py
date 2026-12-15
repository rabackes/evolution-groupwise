"""A mock of the REST interface of OpenText Filr, as far as e-gw-filr.c uses it.

The answers follow a Filr 26.2 server: 200 (not 201) for what is created, times as ISO 8601 text.
User "täst", password "pässwort"; the hidden folder for mail attachments has the ID 50.

  GET /_test/filr?KEY=VALUE      changes the behaviour: enabled=0, anonymous=0, share=0 (sharing
                                 is refused), days=N, limit=N (MB), redirect=1 (every answer leads
                                 to another page), delay=SECONDS (of uploads),
                                 page=N (most files in one answer of a folder listing)
  GET /_test/filr-reset          as at the start
  GET /_test/filr-files          "name:size;.." of the files, sorted
  GET /_test/filr-evil           how many requests with a login came to the redirect target
  GET /_test/filr-expire?name=N&days=D
                                 adds a link to file N that expires in D days (negative: has
                                 expired); without days, a link that does not expire
"""
import base64
import datetime
import hashlib
import json
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler

AUTHORIZATION = "Basic " + base64.b64encode("täst:pässwort".encode()).decode()
HIDDEN_FOLDER = "50"
DEFAULTS = {"enabled": 1, "anonymous": 1, "share": 1, "days": 30, "limit": 10, "redirect": 0, "delay": 0, "page": 100}

state = {"files": {}, "next": 100, "evil": 0, **DEFAULTS}


def next_id():
    state["next"] += 1
    return state["next"]


class FilrHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def answer(self, status, value=None, raw=None, headers=()):
        body = raw if raw is not None else b"" if value is None else json.dumps(value).encode()
        self.send_response(status)
        for name, text in headers:
            self.send_header(name, text)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def base(self):
        return "http://" + self.headers["Host"]

    def test_call(self, path, query):
        if path == "/_test/filr-reset":
            state.update(files={}, evil=0, **DEFAULTS)
        elif path == "/_test/filr-files":
            names = sorted(f"{f['name']}:{len(f['data'])}" for f in state["files"].values())
            return self.answer(200, raw=";".join(names).encode())
        elif path == "/_test/filr-evil":
            return self.answer(200, raw=str(state["evil"]).encode())
        elif path == "/_test/filr-expire":
            found = next(f for f in state["files"].values() if f["name"] == query["name"])
            found["shares"].append(None if "days" not in query else
                                   datetime.datetime.now(datetime.timezone.utc) +
                                   datetime.timedelta(days=int(query["days"])))
            return self.answer(200, raw=b"ok")
        else:
            state.update({key: int(value) for key, value in query.items()})
        return self.answer(200, raw=b"ok")

    def upload(self, folder, query, body):
        time.sleep(state["delay"])
        if folder != HIDDEN_FOLDER or query.get("from_mail_plugin") != "true":
            return self.answer(404, {"code": "FOLDER_NOT_FOUND", "message": "No such folder"})
        if query["md5"] != hashlib.md5(body).hexdigest():
            return self.answer(400, {"code": "FILE_CHECKSUM_FAILED", "message": "Checksum"})
        if any(f["name"] == query["file_name"] for f in state["files"].values()):
            return self.answer(409, {"code": "FILE_EXISTS", "message": "A file with the name already exists."})
        file_id, entry = f"f{next_id()}", next_id()
        state["files"][file_id] = {"name": query["file_name"], "data": body, "entry": entry, "shares": []}
        return self.answer(200, {"id": file_id, "name": query["file_name"], "owning_entity": {"id": entry}})

    def share(self, entry, body):
        wanted = json.loads(body)
        assert wanted["recipient"] == {"type": "public_link"}
        if not state["share"]:
            return self.answer(403, {"code": "ACCESS_DENIED", "message": "You may not share this file"})
        file_id = next(i for i, f in state["files"].items() if f["entry"] == entry)
        name = urllib.parse.quote(state["files"][file_id]["name"])
        expires = datetime.datetime.now(datetime.timezone.utc) + datetime.timedelta(days=wanted["days_to_expire"])
        state["files"][file_id]["shares"].append(expires)
        return self.answer(200, {"id": next_id(), "expiration": expires.strftime("%Y-%m-%dT%H:%M:%SZ"), "permalinks": [
            {"rel": "view", "href": f"{self.base()}/view/{file_id}"},
            {"rel": "download", "href": f"{self.base()}/public/{file_id}/{name}?a=1&b=2"}]})

    def children(self, folder, query):
        if folder != HIDDEN_FOLDER:
            return self.answer(404, {"code": "FOLDER_NOT_FOUND", "message": "No such folder"})
        first, count = int(query.get("first", 0)), min(int(query.get("count", 100)), state["page"])
        files = sorted(state["files"].items(), key=lambda item: item[1]["entry"])
        items = [{"id": i, "name": f["name"], "doc_type": "file", "owning_entity": {"id": f["entry"]}}
                 for i, f in files[first:first + count]]
        return self.answer(200, {"first": first, "count": len(items), "total": len(files), "items": items})

    def shares(self, entry):
        found = next((f for f in state["files"].values() if f["entry"] == entry), None)
        if found is None:
            return self.answer(404, {"code": "NOT_FOUND"})
        items = [{"id": n + 1, "recipient": {"type": "public_link"}, **(
            {} if e is None else {"expiration": e.strftime("%Y-%m-%dT%H:%M:%SZ")})}
            for n, e in enumerate(found["shares"])]
        return self.answer(200, {"first": 0, "count": len(items), "total": len(items), "items": items})

    def handle_call(self):
        url = urllib.parse.urlsplit(self.path)
        query = dict(urllib.parse.parse_qsl(url.query))
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0))
        parts = url.path.strip("/").split("/")

        if parts[0] == "_test":
            return self.test_call(url.path, query)
        if parts[0] == "evil":
            state["evil"] += "Authorization" in self.headers
            return self.answer(200, {})
        if parts[0] == "public":    # the link in the mail: no login
            found = state["files"].get(parts[1])
            return self.answer(200, raw=found["data"]) if found else self.answer(404)
        if state["redirect"]:
            return self.answer(302, headers=[("Location", self.base() + "/evil")])
        if self.headers.get("Authorization") != AUTHORIZATION:
            return self.answer(401, {"code": "UNAUTHORIZED"}, headers=[("WWW-Authenticate", 'Basic realm="Filr"')])

        call = (self.command, *parts[1:])
        if call == ("GET", "self"):
            return self.answer(200, {"id": 20, "title": "Täst User", "hidden_mails_folder": {"id": int(HIDDEN_FOLDER)},
                                     "email_plugin_config": {
                                         "enabled": bool(state["enabled"]), "anonymous": bool(state["anonymous"]),
                                         "attachment_policy": 1, "attachment_size": state["limit"],
                                         "expiration_policy": 1, "days_to_expire": state["days"]}})
        if call == ("GET", "release_info"):
            return self.answer(200, {"product_name": "Filr", "product_version": "26.2"})
        if call[:2] == ("POST", "folders") and call[3:] == ("library_files",):
            return self.upload(call[2], query, body)
        if call[:2] == ("GET", "folders") and call[3:] == ("library_children",):
            return self.children(call[2], query)
        if call[:2] == ("GET", "folder_entries") and call[3:] == ("shares",):
            return self.shares(int(call[2]))
        if call[:2] == ("POST", "folder_entries") and call[3:] == ("shares",):
            return self.share(int(call[2]), body)
        if call[:2] == ("DELETE", "files"):
            return self.answer(204 if state["files"].pop(call[2], None) else 404)
        return self.answer(404, {"code": "NOT_FOUND"})

    do_GET = do_POST = do_DELETE = handle_call
