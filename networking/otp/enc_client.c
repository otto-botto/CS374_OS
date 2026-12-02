#include <stdio.h> // printf, perror
#include <stdlib.h> // exit, strtol
#include <string.h> //memcpy
#include <errno.h> //errno and ERANGE for strtol
#include <netinet/in.h> //in_addr, sockaddr_in
#include <netdb.h> // gethostbyname() get the DNS
#include <sys/socket.h> //socket(), connect(), bind(), etc.
#include <sys/types.h> //
#include <sys/wait.h> // waitpid
#include <sys/stat.h> // stat()
#include <unistd.h> //read(), write(), close() fd's
#include <arpa/inet.h> //inet_ntoa


/* report errors */
void error(const char *msg) {
    perror(msg); // perror does not call exit, but error does
    exit(EXIT_FAILURE);
}

/* helper method to get the size of the file */
long long getFileSize(const char *fileName) {
    struct stat st;
    if (stat(fileName, &st) == -1) {
        perror("stat");
        exit(EXIT_FAILURE);
    }
    if (!S_ISREG(st.st_mode)) {
        perror("not a regular file");
        exit(EXIT_FAILURE);
    }
    return st.st_size;
}

/* helper method to copy the characters into the given buffer
 * copy one less since we don't need '\n' to send to server
 * returns 0 on success and -1 if there are invalid characters
 */
int copyFile(const char *fileName, char *buffer, long long length) {
    FILE *file = fopen(fileName, "r");
    int c;
    int count = 0;
    while ((c = fgetc(file)) != '\n' && count < length) {
        if ((c < 'A' && c != ' ') || c > 'Z') {
            return -1;
        }
        buffer[count] = c;
        count++;
    }
    return 0;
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

char *handleServer(int connectionSocket, long long fileSize, const char *plaintextFile, const char *keyFile) {
    char answer[2];

    // 1. send the id word, encrypt
    int sendIdWord = sendNBytes(connectionSocket, "encrypt", sizeof("encrypt"));
    if (sendIdWord < 0) {
        error("Client: send id word error");
    }

    // 2.a check that the server returned "a", if not "a"", error
    int receiveAnswerWordBytes = receiveNBytes(connectionSocket, answer, 1);
    if (receiveAnswerWordBytes < 0) {
        error("Client: recv error answer word length.");
    }else if (memcmp(answer, "a", 1) != 0) {
        error("Client: recv error answer word length.");
    }
    answer[1] = '\0';

    // 3. send the length of the plaintext, not accounting for '\n'
    uint32_t msgLength = fileSize - 1;
    int sendPlaintextLength = sendLength(connectionSocket, msgLength);
    if (sendPlaintextLength < 0) {
        error("Client: send error plaintext word length.");
    }
    // 3.a prepare the plaintext, allocate memory, open and read the file into an array
    char *plaintext = calloc(sizeof(char), fileSize - 1);
    // TODO: if calloc fails
    int copyPlaintext = copyFile(plaintextFile, plaintext, fileSize);
    if (copyPlaintext == -1) {
        free(plaintext);
        fprintf(stderr, "Invalid char in plaintext\n");
        exit(EXIT_FAILURE);
    }

    // 4. send plaintext
    int sendPlaintext = sendNBytes(connectionSocket, plaintext, msgLength);
    if (sendPlaintext < 0) {
        free(plaintext);
        error("Client: send error plaintext.");
    }

    // prepare the key, allocate memory, open and read the file into an array
    char *key = calloc(sizeof(char), fileSize - 1);
    // TODO: if calloc fails
    int copyKey = copyFile(keyFile, key, fileSize);
    if (copyKey == -1) {
        // cleanup plaintext & key
        free(plaintext);
        free(key);
        fprintf(stderr, "Invalid char in key\n");
        exit(EXIT_FAILURE);
    }

    // 5. send key
    int sendKey = sendNBytes(connectionSocket, key, msgLength);
    if (sendKey < 0) {
        free(plaintext);
        free(key);
        error("Client: send error key");
    }

    // prepare the cipher, allocate memory
    char *cipher = calloc(sizeof(char), fileSize);
    //TODO: if calloc fails

    // 6. receive cipher
    int receiveCipher = receiveNBytes(connectionSocket, cipher, msgLength);
    if (receiveCipher < 0) {
        free(plaintext);
        free(key);
        free(cipher);
        error("Client: recv error cipher");
    }
    cipher[fileSize] = '\n';

    // cleanup allocations
    free(plaintext);
    free(key);
    // close the socket
    close(connectionSocket);

    return cipher;
}


/* set up the client's address struct */
struct sockaddr_in setupAddressStruct(int portNumber, char *hostName) {
    // get the DNS domain name system entry for this host name
    // DNS turns www.google.com into an IP address
    // here we need the IP address for the server, localhost
    struct hostent *hostInfo = gethostbyname(hostName);
    if (hostInfo == NULL || hostInfo->h_addrtype != AF_INET) {
        fprintf(stderr, "client: error, no such host %s\n", hostName);
        exit(EXIT_FAILURE);
    }

    // set up the fields with the values that are ready: family and port
    struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_port = htons(portNumber), // host -> network, short
    };
    // set up the server's IP from the DNS entry (already network order in h_addr_list)
    // declaring address above gives me 16 bytes, memcpy is writing bytes 4 through 8
    memcpy(&address.sin_addr, hostInfo->h_addr_list[0],sizeof(address.sin_addr));
    return address;
}

int main(int argc, char **argv) {
    int connectionSocket, portNumber, idWordSent, idWordRecvd;
    struct sockaddr_in clientAddress; // filled out by connect()

    long parsed;
    char *end;

    // check arguments
    if (argc < 4) {
        fprintf(stderr, "provide plaintext, key and port\n");
    }

    // create a socket to request a connection
    connectionSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (connectionSocket < 0) {
        error("error opening socket");
    }

    // set up socket address struct
    errno = 0;
    parsed = strtol(argv[3], &end, 10);
    // no numbers, mix numbers and other chars, too big of a number, outside port number range
    if (end == argv[3] || *end != '\0' || errno == ERANGE || parsed < 1 || parsed > 65535 ) {
        fprintf(stderr, "invalid port %s\n", argv[3]);
    }
    portNumber = (int)parsed;
    portNumber = (int)parsed;
    clientAddress = setupAddressStruct(portNumber, "localhost");

    // connect to a listening server
    if (connect(connectionSocket, (struct sockaddr *)&clientAddress, sizeof(clientAddress)) < 0) {
        error("CLIENT: error connecting\n");
    }

    long long bytes = getFileSize(argv[1]);
    // send and receive
    char *returnedCipher = handleServer(connectionSocket, bytes, argv[1], argv[2]);

    fprintf(stdout,"%s\n", returnedCipher);

    free(returnedCipher);
    return 0;
}



























