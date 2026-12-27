import os
import sqlite3

def reset_db():
    root = "F:\\Soft"
    for dirpath, dirnames, filenames in os.walk(root):
        if "aimp_terabox" in dirpath.lower() and "plugins" in dirpath.lower():
            db_path = os.path.join(dirpath, "data", "data.db")
            if os.path.exists(db_path):
                print(f"Found DB: {db_path}")
                try:
                    conn = sqlite3.connect(db_path)
                    cursor = conn.cursor()
                    cursor.execute("UPDATE x_users SET login_fails = 0 WHERE username = 'admin'")
                    conn.commit()
                    conn.close()
                    print("Reset successful!")
                    return True
                except Exception as e:
                    print(f"Error: {e}")
    return False

if __name__ == "__main__":
    if not reset_db():
        print("Could not find or reset DB.")
