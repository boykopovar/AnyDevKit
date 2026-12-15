struct PayloadArguments {
    void* Function;
    void* Pipe;
    void* Pair;
    void* PipeAddress;
    void* DataBase;
    int* Result;
};

static_assert(sizeof(PayloadArguments) == 48);

extern "C" unsigned char __adk_bss_start[];
extern "C" unsigned char __adk_bss_end[];

int main();

extern "C" int AnyDevKitElfEntry(PayloadArguments* arguments) {
    if (arguments == nullptr || arguments->Result == nullptr) return 1;
    for (auto current = __adk_bss_start; current != __adk_bss_end; ++current) *current = 0;
    const int result = main();
    *arguments->Result = result;
    return result;
}
