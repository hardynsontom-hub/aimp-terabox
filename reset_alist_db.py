import sqlite3
import os
import subprocess

def find_db():
    try:
        # Try to find the directory using powershell to handle encoding better
        cmd = 'powershell -Command "Get-ChildItem -Path \'F:\\Soft\' -Recurse -Directory -Filter \'aimp_terabox\' | Where-Object { $_.FullName -like \'*\\Plugins\\*\'} | Select-Object -First 1 | Select-Object -ExpandProperty FullName"'
        path = subprocess.check_output(cmd, shell=True).decode('utf-8', errors='ignore').strip()
        if path:
            db_path = os.path.join(path, "data", "data.db")
            if os.path.exists(db_path):
                return db_path
    except Exception as e:
        print(f"Error finding DB: {e}")
    return None

db_path = find_db()
if db_path:
    print(f"Found database at: {db_path}")
    try:
        conn = sqlite3.connect(db_path)
        cursor = conn.cursor()
        
        # Reset login fails for admin
        cursor.execute("UPDATE x_users SET login_fails = 0 WHERE username = 'admin'")
        conn.commit()
        print("Successfully reset login_fails for 'admin'")
        
        conn.close()
    except Exception as e:
        print(f"Database error: {e}")
else:
    print("Could not locate AList database.")
