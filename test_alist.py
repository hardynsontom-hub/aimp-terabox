import requests
import json

resp = requests.post("http://127.0.0.1:5244/api/auth/login", json={"username":"admin", "password":"admin"})
token = resp.json()["data"]["token"]

headers = {"Authorization": token}
r1 = requests.get("http://127.0.0.1:5244/api/admin/storage/list?page=1&per_page=100", headers=headers)
print("STORAGE LIST:")
print(json.dumps(r1.json(), indent=2))

r2 = requests.post("http://127.0.0.1:5244/api/fs/list", json={"path":"/terabox", "password": "", "page": 1, "per_page": 0, "refresh": True}, headers=headers)
print("\nFS LIST:")
print(json.dumps(r2.json(), indent=2))
