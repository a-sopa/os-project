#define _XOPEN_SOURCE 700

#include "filesystem.h"
#include "constants.h"

#include <sys/stat.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <dirent.h>


int path_exists(const char *path){
  struct stat st;

  if (stat(path, &st) != 0)
	return 0;

  return S_ISDIR(st.st_mode);
}

int file_exists(const char *path){
  struct stat st;

  if (stat(path, &st) != 0)
	return 0;

  return S_ISREG(st.st_mode);
}

int absolute_path(const char *path, char *buffer, size_t size){
  char *resolved = realpath(path, NULL);

  if (resolved == NULL)
	return 1;

  if (strlen(resolved) >= size) {
	free(resolved);
	return 1;
  }

  strcpy(buffer, resolved);

  free(resolved);
  return 0;
}

static int filter_conf(const struct dirent *entry){
	const char *ext = strrchr(entry->d_name, '.'); // ext-> aponta para a extensão do ficheiro de entrada
	return (ext && strcmp(ext, ".conf") == 0); //Verificar se a extensão é .conf
}

int get_conf_files(const char *dirpath, struct dirent ***fileList){
  	return scandir(dirpath, fileList, filter_conf, alphasort);
}

int writeAll(int fd, const char *buffer, size_t num){
	size_t done = 0;

	while (done < num){
		ssize_t bytes_written = write(fd, buffer + done, num - done);

		if (bytes_written <= 0){
			perror("write error");
			return EXIT_FAILURE;
		}

		done += (size_t)bytes_written;
	}
	return EXIT_SUCCESS;
}

ssize_t readAll(int fd, char *buffer){
	size_t done = 0;
	while (done < MAX_BUFFER_SIZE){
		ssize_t bytes_read = read(fd, buffer + done, MAX_BUFFER_SIZE - done);

		if(bytes_read < 0){
			perror("read error");
			return -1;
		}

		if (bytes_read == 0)
			break;

		done += (size_t)bytes_read;
	}	
	return (ssize_t)done;
}

int copy_file(char *src_file, char *dst_file){
	int fd_src = open(src_file, O_RDONLY);
	if(fd_src < 0){
		perror("open sourcefile error");
		return EXIT_FAILURE;
	}

	int fd_dst = open(dst_file, O_WRONLY | O_CREAT | O_TRUNC, OPEN_PERMISSION);
	if(fd_dst < 0){
		perror("open destiny file error");
		return EXIT_FAILURE;
	}

	char buffer[MAX_BUFFER_SIZE + 1];

	while(1){
		ssize_t bytes_read = readAll(fd_src, buffer); //Ler o ficheiro original

		if (bytes_read < 0){ //Erro de leitura
			close(fd_src);
			close(fd_dst);
			return EXIT_FAILURE;
		}

		if (bytes_read == 0){ //Fim da leitura
			break;
		}

		if(writeAll(fd_dst, buffer, (size_t)bytes_read) != EXIT_SUCCESS){ //Escrever no ficheiro de destino
			close(fd_src);
			close(fd_dst);
			return EXIT_FAILURE;
		}
	}
	close(fd_src);
	close(fd_dst);
	return EXIT_SUCCESS;
}

int copy_directory_recursive(const char *src_dir, const char *dst_dir){
	mkdir(dst_dir, MKDIR_PERMISSION);

	DIR *dir = opendir(src_dir);
	if (!dir){
		perror("opendir() error");
		return EXIT_FAILURE;
	}

	struct dirent *entry;
	while((entry = readdir(dir)) != NULL){
		if(!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")){
			continue;
		}

		char src_path[PATH_MAX];
		char dst_path[PATH_MAX];

		snprintf(src_path, sizeof(src_path), "%s/%s", src_dir, entry->d_name);
		snprintf(dst_path, sizeof(dst_path), "%s/%s", dst_dir, entry->d_name);

		if (path_exists(src_path)){ //Caso seja uma diretoria
			if(copy_directory_recursive(src_path, dst_path) != EXIT_SUCCESS){
				closedir(dir);
				return EXIT_FAILURE;
			}
		}
		else if (file_exists(src_path)){ //Caso seja um ficheiro
			if(copy_file(src_path, dst_path) != EXIT_SUCCESS){
				closedir(dir);
				return EXIT_FAILURE;
			}
		}
	}
	closedir(dir);
	return EXIT_SUCCESS;
}

int copy_directory(const char *src_dir, const char *reservation_id, const char *vm_id){
	char vm_dir[PATH_MAX];

	snprintf(vm_dir, sizeof(vm_dir), "tmp/CloudIST/%s/", NUMERO_GRUPO);
	mkdir("/tmp/CloudIST", MKDIR_PERMISSION);
	
	snprintf(vm_dir, sizeof(vm_dir), "/tmp/CloudIST/%s/%s", NUMERO_GRUPO, reservation_id);
	mkdir(vm_dir, MKDIR_PERMISSION);

	snprintf(vm_dir, sizeof(vm_dir), "/tmp/CloudIST/%s/%s/%s", NUMERO_GRUPO, reservation_id, vm_id);
	mkdir(vm_dir, MKDIR_PERMISSION);

	return copy_directory_recursive(src_dir, vm_dir);
}

void free_list(struct dirent **list, int length){
	if (list == NULL) return;

	for (int i = 0; i < length; i++){
		free(list[i]);
	}
	free(list);
}