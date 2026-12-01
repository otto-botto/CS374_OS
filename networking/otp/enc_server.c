#include <stdio.h> // printf, perror
#include <stdlib.h> // exit, strtol
#include <string.h> //memcpy
#include <errno.h> //errno and ERANGE for strtol
#include <netinet/in.h> //in_addr, sockaddr_in
#include <sys/socket.h> //socket(), connect(), bind(), etc.
#include <sys/types.h> //
#include <sys/wait.h> // waitpid
#include <unistd.h> //read(), write(), close() fd's
#include <arpa/inet.h> //inet_ntoa


#define CONN_QUEUE 5
#define MAX_LENGTH 100000 // biggest file has 69K characters

void error(const char *msg);
struct sockaddr_in setupAddressStruct(int portNumber);
int sendNBytes(int socketFD, const char *array, uint32_t lengthBytes);
int sendLength(int socketFD, uint32_t len);
int receiveNBytes(int socketFD, char *buffer, uint32_t lengthBytes);
int receiveLength(int socketFD, uint32_t *lenInHostOrder);
void handleClient(int connectionSocket);
int encrypt(char *plaintext, char *key, char *ciphertext, uint32_t length);



/* report error and exit with failure */
void error(const char *msg) {
    perror(msg); // perror adds system error code
    exit(EXIT_FAILURE);
}

/* helper send n bytes: works to send the word, plaintext, and key
 * 0 == success, -1 == failure
 */
int sendNBytes(int socketFD, const char *array, uint32_t lengthBytes){
    size_t totalBSent = 0;
    while (totalBSent < lengthBytes) {
        // send (what socket, where unsent bytes start, how many bytes are left to send, flags)
        ssize_t bytes = send(socketFD, &array[totalBSent], (lengthBytes - totalBSent), 0);
        if (bytes < 0) {
            return -1;
        }
        totalBSent += bytes;
    }
    return 0;
}

/* helper send length, 4 bytes: works to send the length of the message
 * 0 == success, -1 == failure
 */
int sendLength(int socketFD, uint32_t len) {

    uint32_t lenInNetOrder = htonl(len);
    char *ptr = (char *)&lenInNetOrder; // loop through len one byte at a time
    size_t totalBytes = sizeof(len); // 4 bytes, 32 bits
    size_t totalBSent = 0;

    while (totalBSent < totalBytes ) {
        ssize_t bytes = send(socketFD, ptr + totalBSent, totalBytes - totalBSent, 0);
        if (bytes < 0) {
            return -1;
        }
        totalBSent += bytes;
    }
    return 0;
}

/* helper receive n bytes: works to receive the word, plaintext, and key
 * 0 == success, -1 == failure
 */
int receiveNBytes(int socketFD, char *buffer, uint32_t lengthBytes) {
    size_t totalBReceived = 0;
    while (totalBReceived < lengthBytes) {
        ssize_t bytes = recv(socketFD, &buffer[totalBReceived], lengthBytes - totalBReceived, 0);
        if (bytes <= 0) { // recv returning 0 means connection is closed
            return -1;
        }
        totalBReceived += bytes;
    }
    return 0;
}

/* helper receive length: works to receive the length of the message
 * stores the length in *lenInHostOrder
 * 0 == success, -1 == failure
 */
int receiveLength(int socketFD, uint32_t *lenInHostOrder) {
    uint32_t lenInNetOrder;
    char *ptr = (char *)&lenInNetOrder; // this is where the length is saved in network order
    size_t totalBytes = sizeof(lenInNetOrder); // 4 bytes
    size_t totalBReceived = 0;

    while (totalBReceived < totalBytes) {
        ssize_t bytes = recv(socketFD, ptr + totalBReceived, totalBytes - totalBReceived, 0);
        if (bytes <= 0) { // == 0 connection closed, < 0 connection failed
            return -1;
        }
        totalBReceived += bytes;
    }

    *lenInHostOrder = ntohl(lenInNetOrder);
    return 0;
}

/* helper free: free memory and close fd in child process*/
void cleanUpChild(char *buffer, int connectionSocket) {
    free(buffer);
    close(connectionSocket);
}

/* helper encrypt plaintext: given buffers for plaintext, key and ciphertext
 * and the length of the message, encrypts plaintext into ciphertext
 * 0 == success, -1 == failure
 */
int encrypt(char *plaintext, char *key, char *ciphertext, uint32_t length) {
    if (length == 0) {
        return -1;
    }
    for (uint32_t i = 0; i < length; i++) {
        int p;
        int k;

        if (plaintext[i] == ' ') {
            p = 26;
        }else if (plaintext[i] < 'A' || plaintext[i] > 'Z') {
            fprintf(stderr, "Invalid character in plaintext.\n");
            return -1;
        }else {
            p = plaintext[i] - 'A';
        }

        if (key[i] == ' ') {
            k = 26;
        }else if (key[i] < 'A' || key[i]  > 'Z') {
            fprintf(stderr, "Invalid character in key.\n");
            return -1;
        }else {
            k = key[i] - 'A';
        }
        int symbol = (p + k) % 27;
        if (symbol == 26) {
            ciphertext[i] = ' ';
        }else {
            ciphertext[i] = symbol + 'A';
        }
    }
    return 0;
}


/* helper handle the client: check the word "encrypt\0", receive the length, receive the plaintext and key
 * check that plaintext length and key length are equal and equal to the length, return accept or reject,
 * encrypt the plaintext with the key, send ciphertext, and free buffers and close sockets
 */
void handleClient(int connectionSocket) {
    char idWord[8];
    uint32_t msgLength;
    int receiveIdWordBytes = receiveNBytes(connectionSocket, idWord, 8);
    if (receiveIdWordBytes < 0) {
        fprintf(stderr,"error reading id word\n");
        sendNBytes(connectionSocket, "r", 1);
        exit(EXIT_FAILURE);
    }else if (memcmp(idWord, "encrypt", 8) != 0) {
        fprintf(stderr,"wrong id word\n");
        sendNBytes(connectionSocket, "r", 1);
        exit(EXIT_FAILURE);
    }
    // accept
    if (sendNBytes(connectionSocket, "a", 1) < 0) {
        fprintf(stderr, "failed to send a for accept\n");
        exit(EXIT_FAILURE);
    }
    int receiveLengthBytes = receiveLength(connectionSocket, &msgLength);
    if (receiveLengthBytes < 0) {
        fprintf(stderr, "error receiving message length\n");
        close(connectionSocket);
        exit(EXIT_FAILURE);
    }
    // check for very long message
    if (msgLength > MAX_LENGTH) {
        fprintf(stderr, "Message length exceeds max\n");
        exit(EXIT_FAILURE);
    }

    // allocate memory for each text buffer
    char *plaintext = malloc(msgLength * sizeof(char));
    if (plaintext == NULL) {
        fprintf(stderr, "malloc failed on plaintext\n");
        exit(EXIT_FAILURE);
    }
    char *key = malloc(msgLength * sizeof(char));
    if (key == NULL) {
        fprintf(stderr, "malloc failed on key\n");
        exit(EXIT_FAILURE);
    }
    char *ciphertext = malloc(msgLength * sizeof(char));
    if (ciphertext == NULL) {
        fprintf(stderr, "malloc failed on ciphertext\n");
        exit(EXIT_FAILURE);
    }

    // receive each plaintext and key
    int plainBytesRcvd = receiveNBytes(connectionSocket, plaintext, msgLength);
    if (plainBytesRcvd  == -1) {
        fprintf(stderr, "receive error plaintext\n");
        cleanUpChild(plaintext, connectionSocket);
        exit(EXIT_FAILURE);
    }
    int keyBytesRcvd = receiveNBytes(connectionSocket, key, msgLength);
    if (keyBytesRcvd == -1) {
        fprintf(stderr, "receive error key\n");
        cleanUpChild(key, connectionSocket);
        free(plaintext);
        exit(EXIT_FAILURE);
    }

    // send cipher
    //TODO encode
    // memcpy(ciphertext, plaintext, msgLength);
    int encResult = encrypt(plaintext, key, ciphertext, msgLength);
    if (encResult == -1) {
        fprintf(stderr,"error encrypting\n");
        free(plaintext);
        free(key);
        free(ciphertext);
        exit(EXIT_FAILURE);
    }
    int cipherBytesSent = sendNBytes(connectionSocket, ciphertext, msgLength);
    if (cipherBytesSent == -1) {
        fprintf(stderr, "send error ciphertext\n");
        cleanUpChild(ciphertext, connectionSocket);
        free(plaintext);
        free(key);
        exit(EXIT_FAILURE);
    }

    // free memory
    free(plaintext);
    free(key);
    free(ciphertext);
    // close socket
    close(connectionSocket);
}

/*
 * set up the server's own local address: which IP and which port to use
 * sockaddr_in is a socket address of type Internet IPv4
 */
struct sockaddr_in setupAddressStruct(int portNumber) {
    struct sockaddr_in server_address = {
        .sin_family = AF_INET, // socket family is IPv4
        .sin_port = htons(portNumber), // port, host -> network, short
        .sin_addr.s_addr = htonl(INADDR_ANY), //ip address, host -> network, long
    };
    return server_address;
}




int main(int argc, char **argv) {
    int connectionSocket;
    socklen_t sizeOfClientInfo = sizeof(struct sockaddr_in);
    long parsed;
    char *end;
    struct sockaddr_in clientAddress; // filled by accept()

    // check num args
    if (argc < 2) {
        fprintf(stderr, "usage: %s <port>\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    // create socket that will listen for connections, it's a fd
    int listenSocket = socket(AF_INET, SOCK_STREAM,0);
    if (listenSocket < 0) {
        error("error opening socket"); // error calls exit(), perror does not
    }

    // set up the address struct for the server socket
    // this just parses the arg given to the function, like 8080
    errno = 0;
    parsed = strtol(argv[1], &end, 10);
    // no numbers, nums & letters, less than range, more than range for socket numbers
    if (end == argv[1] || *end != '\0' || errno == ERANGE || parsed < 1 || parsed > 65535) {
        fprintf(stderr, "Invalid port %s\n", argv[1]);
        exit(EXIT_FAILURE);
    }
    int portNumber = (int) parsed;
    // now have a port and can create the struct for the address
    struct sockaddr_in serverAddress = setupAddressStruct(portNumber);

    // associate the socket (listenSocket) with the address (serverAddress) using bind()
    if (bind(listenSocket, (struct sockaddr *)&serverAddress, sizeof(serverAddress)) < 0) {
        error("error binding socket");
    }

    // start listening for a connection, allow up to 5 connections to queue up
    listen(listenSocket, CONN_QUEUE);

    // accept connections
    while (1) {
        //reaping child processes that have finished
        // int child_status;
        while (waitpid(-1, NULL, WNOHANG) > 0) {
            // do nothing else
        }
        // accept a connection request, this creates a socket
        connectionSocket = accept(listenSocket, (struct sockaddr *)&clientAddress, &sizeOfClientInfo);
        if (connectionSocket < 0) {
            perror("accept()");
            continue;
        }
        fprintf(stderr, "Server: connected to client running at host %s port %d\n",
            inet_ntoa(clientAddress.sin_addr), ntohs(clientAddress.sin_port));

        // fork a child process for each client
        pid_t spawnpid = -5;


        spawnpid = fork();
        switch (spawnpid) {
            case -1: {
                perror("fork()");
                close(connectionSocket);
                break;
            }
            case 0: {
                close(listenSocket);
                handleClient(connectionSocket);
                exit(EXIT_SUCCESS);
            }
            default: {
                close(connectionSocket);
            }

        }



    }
}


