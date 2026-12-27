import requests
import json

def get_token():
    payload = {"username": "admin", "password": "admin"}
    res = requests.post("http://127.0.0.1:5244/api/auth/login", json=payload)
    return res.json()["data"]["token"]

def list_drivers():
    token = get_token()
    headers = {"Authorization": token}
    res = requests.get("http://127.0.0.1:5244/api/admin/driver/names", headers=headers)
    print(json.dumps(res.json(), indent=2))

if __name__ == "__main__":
    list_drivers()
