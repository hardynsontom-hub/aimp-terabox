from terabox_client import TeraBoxClient
import os

def main():
    # Проверка наличия .env
    if not os.path.exists(".env") and not os.getenv("TERABOX_NDUS"):
        print("Ошибка: Файл .env не найден или TERABOX_NDUS не задан.")
        print("Пожалуйста, переименуйте .env.example в .env и вставьте ваш NDUS cookie.")
        return

    try:
        client = TeraBoxClient()
        print("Подключение к TeraBox...")
        
        # Получаем список аудиофайлов
        songs = client.get_audio_files()
        
        if not songs:
            print("В корневой папке аудиофайлы не найдены.")
            return

        print(f"Найдено песен: {len(songs)}\n")
        for i, song in enumerate(songs):
            print(f"[{i+1}] {song['name']}")
        
        # Пример получения ссылки для первого файла
        # choice = input("\nВведите номер песни для получения инфо (или Enter для выхода): ")
        # if choice.isdigit() and 0 < int(choice) <= len(songs):
        #     song = songs[int(choice)-1]
        #     details = client.get_download_link(song['fs_id'])
        #     print(f"\nДетали для {song['name']}:")
        #     print(details)

    except Exception as e:
        print(f"Произошла ошибка: {e}")

if __name__ == "__main__":
    main()
