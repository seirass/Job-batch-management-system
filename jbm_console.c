#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <error.h>
#include <errno.h>




//Initializes the FIFO for communication with jbm coord. 
//creates fifo, if it already exists ignore the error. 
int jbmin_init(char *name){
    

    if (mkfifo(name, 0666) == -1) {
        if (errno != EEXIST) {
            printf("Error creating FIFO\n");
            exit(1);
        }
    
    }


    int fd = open(name, O_WRONLY);
    if (fd == -1) {
        printf("Error opening FIFO for writing\n");
        exit(1);
    }
    return fd;
}

int jbmout_init(char *name){
    if (mkfifo(name, 0666) == -1){
        if (errno != EEXIST) {
            printf("Error creating back FIFO\n");
            exit(1);
        }
    }
    int fd = open("jbm_out", O_RDONLY);
    if (fd == -1){
        printf("Error opening back FIFO for reading\n"); 
        exit(1);
    }
    return fd;
}

void wait_and_write(int fd, int back_fd, char *buffer, size_t size) {
    
    //Waits for user input and writes it to the FIFO until 'exit' is entered.
    // The input is then transferred to jbm coord.
    
    char response[2048];


    while (1) {
        printf("Enter a message to send (or 'shutdown' to quit): ");
        fgets(buffer,size,stdin);
        buffer[strcspn(buffer, "\n")] = 0; 

        // Removes newline character from the end of the input string. 

        if (strcmp(buffer, "exit") == 0) {
            break;
        }
        if (write(fd,buffer,strlen(buffer)+1) == -1) {
            printf("Error writing to FIFO.\nExiting...\n");
            exit(1);
        }

        ssize_t n = read(back_fd, response, sizeof(response) - 1);
        if (n > 0) {
            response[n] = '\0';
            printf("%s", response);
        }
    }
}


//function to handle the operation file by sending a message and receiving a response.
void read_operation_file(char  *filepath, int fd, int back_fd){
    FILE *file = fopen(filepath, "r");
    if (file == NULL){
        perror("Error opening file");
        return;
    }

    char line[256];
    char response[2048];

    while (fgets(line, sizeof(line),file) != NULL){
        line[strcspn(line,"\n")] = '\0';

        if(strlen(line) == 0){
            continue;
        }

        if(write(fd, line,strlen(line)+1) == -1){
            printf("Error writing to FIFO from the operation file.");
            fclose(file);
            exit(1);
        }

        ssize_t n = read(back_fd, response, sizeof(response) - 1);
        if(n>0){
            response[n] = '\0';
            printf("%s",response);
        }
    }

    fclose(file);
}

int main(int argc, char **argv) {
    char *write_pipe = NULL;
    char *read_pipe = NULL;
    char *op_file = NULL;
    char buffer[256];

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-w") == 0 && i + 1 < argc) {
            write_pipe = argv[++i];
        } else if (strcmp(argv[i], "-r") == 0 && i + 1 < argc) {
            read_pipe = argv[++i];
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            op_file = argv[++i];
        }
    }

    if (write_pipe == NULL || read_pipe == NULL) {
        fprintf(stderr, "Usage: %s -w <write_pipe> -r <read_pipe> [-o <operation_file>]\n", argv[0]);
        return 1;
    }

    int fd = jbmin_init(write_pipe);
    int b_fd = jbmout_init(read_pipe); 

    if (op_file != NULL) {
        read_operation_file(op_file, fd, b_fd);
    }

    wait_and_write(fd, b_fd, buffer, sizeof(buffer));
    
    close(fd);
    close(b_fd);
    
    unlink(write_pipe);
    unlink(read_pipe);

    return 0;
}