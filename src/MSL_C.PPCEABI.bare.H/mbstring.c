typedef unsigned short wchar_t;
typedef unsigned long size_t;

size_t wcstombs(char* s, const wchar_t* pwcs, size_t n) {
    size_t i = 0;
    char c;

    while (i < n) {
        c = *pwcs++;
        *s++ = c;
        if (c == 0) {
            break;
        }
        i++;
    }
    return i;
}
