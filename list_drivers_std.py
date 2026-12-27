import urllib.request
import json

def request(url, data=None, headers={}):
    req = urllib.request.Request(url, data=json.dumps(data).encode() if data else None, headers=headers)
    if data:
        req.add_header('Content-Type', 'application/json')
    with urllib.request.urlopen(req) as res:
        return json.loads(res.read().decode())

def run():
    try:
        login = request("http://127.0.0.1:5244/api/auth/login", {"username": "admin", "password": "admin"})
        token = login["data"]["token"]
        drivers = request("http://127.0.0.1:5244/api/admin/driver/names", headers={"Authorization": token})
        print(json.dumps(drivers, indent=2))
    except Exception as e:
        print(f"Error: {e}")

if __name__ == "__main__":
    run()
