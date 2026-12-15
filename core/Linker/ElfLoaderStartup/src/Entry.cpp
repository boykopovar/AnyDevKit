struct PayloadArguments {
    void* Function;
    void* Pipe;
    void* Pair;
    void* PipeAddress;
    void* DataBase;
    int* Result;
};

static_assert(sizeof(PayloadArguments) == 48);

int main();

extern "C" int AnyDevKitElfEntry(PayloadArguments* arguments) {
    if (arguments == nullptr || arguments->Result == nullptr) return 1;
    const int result = main();
    *arguments->Result = result;
    return result;
}
