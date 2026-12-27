import os
import sqlite3

def explore_db():
    root = "F:\\Soft"
    for dirpath, dirnames, filenames in os.walk(root):
        if "aimp_terabox" in dirpath.lower() and "plugins" in dirpath.lower():
            db_path = os.path.join(dirpath, "data", "data.db")
            if os.path.exists(db_path):
                conn = sqlite3.connect(db_path)
                cursor = conn.cursor()
                cursor.execute("PRAGMA table_info(x_users)")
                cols = cursor.fetchall()
                print("Columns in x_users:", [c[1] for c in cols])
                conn.close()
                return

if __name__ == "__main__":
    explore_db()
