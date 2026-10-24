int main() {
    char arr[13] = "Hello World!\n";
    
    __builtin_write(1, &arr[0], 13);
    __builtin_exit(0);

    return 0;
}
