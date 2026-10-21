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
	char *ext = strrchr(entry->d_name, '.'); // ext-> aponta para a extensão do ficheiro de entrada
	return (ext && strcmp(ext, ".conf") == 0); //Verificar se a extensão é .conf
}

int get_conf_files(char *dirpath, struct dirent ***fileList){
  	return scandir(dirpath, fileList, filter_conf, alphasort);
}

int writeAll(){

}

int readAll(char *filename){
	int fd = open(filename, O_RDONLY);

	if(fd < 0){
		perror("open error");
		return EXIT_FAILURE;
	}

	char buffer[MAX_BUFFER_SIZE + 1];

	int done = 0;
	while (done < MAX_BUFFER_SIZE){
		int bytes_read = read(fd, buffer + done, MAX_BUFFER_SIZE - done);

		if(bytes_read < 0){
			perror("read error");
			return EXIT_FAILURE;
		}

		if (bytes_read == 0)
			break;

		done += bytes_read;
	}	

	close(fd);
	return EXIT_SUCCESS;
}

int copy_file(){

}

int copy_directory_recursive(const char *src_dir, char *vm_dir){

}

int copy_directory(const char *src_dir, const char *reservation_id, const char *vm_id){
	char vm_dir[PATH_MAX];

	mkdir("/tmp/CloudIST", MKDIR_PERMISSION);

	snprintf(vm_dir, sizeof(vm_dir), "/tmp/CloudIST/%s/", reservation_id);
	mkdir(vm_dir, MKDIR_PERMISSION);

	snprintf(vm_dir, sizeof(vm_dir), "/tmp/CloudIST/%s/%s", reservation_id, vm_id);
	mkdir(vm_dir, MKDIR_PERMISSION);

	return copy_directory_recursive(src_dir, vm_dir);
}