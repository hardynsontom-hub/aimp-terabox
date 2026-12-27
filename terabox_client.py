import requests
import os
from dotenv import load_dotenv

load_dotenv()

class TeraBoxClient:
    def __init__(self, ndus=None):
        self.ndus = ndus or os.getenv("TERABOX_NDUS")
        if not self.ndus:
            raise ValueError("NDUS cookie is required. Set it in .env or pass to constructor.")
        
        self.base_url = "https://www.terabox.com/api"
        self.headers = {
            "User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36",
            "Cookie": f"ndus={self.ndus}"
        }

    def list_files(self, directory="/", limit=1000):
        """
        Получает список файлов в указанной директории.
        """
        params = {
            "method": "list",
            "dir": directory,
            "order": "time",
            "desc": "1",
            "showempty": "0",
            "web": "1",
            "page": "1",
            "num": limit,
            "app_id": "250528" # Стандартный AppID для веб-версии
        }
        
        response = requests.get(f"{self.base_url}/list", params=params, headers=self.headers)
        if response.status_code != 200:
            return {"error": f"HTTP {response.status_code}", "content": response.text}
        
        return response.json()

    def get_audio_files(self, directory="/"):
        """
        Фильтрует список файлов, оставляя только аудио.
        """
        data = self.list_files(directory)
        if "list" not in data:
            return []
        
        audio_extensions = ('.mp3', '.wav', '.flac', '.m4a', '.ogg')
        audio_files = []
        
        for item in data["list"]:
            if item.get("isdir") == "0":
                filename = item.get("server_filename", "").lower()
                if filename.endswith(audio_extensions):
                    audio_files.append({
                        "name": item.get("server_filename"),
                        "size": item.get("size"),
                        "fs_id": item.get("fs_id"),
                        "path": item.get("path"),
                        "thumbs": item.get("thumbs")
                    })
        
        return audio_files

    def get_download_link(self, fs_id):
        """
        Пытается получить прямую ссылку на файл. 
        Внимание: прямые ссылки в TeraBox часто требуют специфических заголовков или кук.
        """
        # Это упрощенный пример, получение ссылки может быть сложнее
        params = {
            "method": "filemetas",
            "fsids": f"[{fs_id}]",
            "dlink": "1",
            "app_id": "250528"
        }
        response = requests.get(f"{self.base_url}/filemetas", params=params, headers=self.headers)
        return response.json()

if __name__ == "__main__":
    try:
        client = TeraBoxClient()
        print("Поиск аудиофайлов в корневой директории...")
        songs = client.get_audio_files()
        
        if not songs:
            print("Аудиофайлы не найдены.")
        else:
            for i, song in enumerate(songs):
                print(f"{i+1}. {song['name']} ({int(song['size'])/1024/1024:.2f} MB)")
    except Exception as e:
        print(f"Ошибка: {e}")
