"""Exercise the actual native HTTP listener with a regular LAN client."""
import http.client
import json
import socket
import subprocess
import sys
import time

with socket.socket() as reserve:
    reserve.bind(("127.0.0.1", 0))
    port = reserve.getsockname()[1]
process = subprocess.Popen([sys.argv[1], str(port)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, text=True)
def request(method, path, body=None, headers=None):
    connection = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
    connection.request(method, path, json.dumps(body) if body is not None else None,
                       {"Content-Type": "application/json", "User-Agent": "DF-New/3.0.1 (build/999)", **(headers or {})})
    response = connection.getresponse()
    status, data = response.status, json.loads(response.read())
    connection.close()
    return status, data
try:
    assert process.stdout.readline().strip() == "READY"
    assert request("GET", "/health")[1]["integrated"]
    payload = {"name": "Network test", "data": "LAN payload", "api_version_id": "999"}
    code, uploaded = request("PUT", "/api/local/upload", payload)
    assert code == 200, uploaded
    id_ = uploaded["level_id"]
    assert request("GET", "/levels/"+id_+"/data.json") == (200, "LAN payload")
    assert request("GET", "/levels.json?metadata=true&page=0&page_size=100")[1]["total"] == 2
    assert request("PUT", "/levels/"+id_+".json", payload)[0] == 403
    assert request("GET", "/health", headers={"Host": "public.example"})[0] == 400
    assert request("PUT", "/api/local/upload", payload, {"Authorization": "Bearer public-token"})[0] == 400
finally:
    if process.poll() is None:
        process.stdin.write("stop\n")
        process.stdin.flush()
    stdout, stderr = process.communicate(timeout=10)
    if process.returncode:
        raise RuntimeError(stderr)
with socket.socket() as client:
    client.settimeout(1)
    assert client.connect_ex(("127.0.0.1", port)) != 0, "Listener was not stopped"
print("Integrated HTTP tests passed")
