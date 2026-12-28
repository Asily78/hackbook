// SPDX-License-Identifier: GPL-3.0-or-later
// Our own small networks on the Neural Engine of this Mac, with the compiler that macOS has. Nothing of it is published, every Mac makes its own.
//   Neural compile FOLDER            FOLDER/model.mil becomes FOLDER/model.hwx
//   Neural run FOLDER BYTES          runs it here with input.bin and keeps the answer in expected.bin
#import <Foundation/Foundation.h>
#import <IOSurface/IOSurface.h>
#import <dlfcn.h>
#import <objc/message.h>
#define SEL_(s) NSSelectorFromString(@s)
static IOSurfaceRef surface(size_t n)
{
    return IOSurfaceCreate((__bridge CFDictionaryRef)@{(id)kIOSurfaceWidth: @(n), (id)kIOSurfaceHeight: @1, (id)kIOSurfaceBytesPerElement: @1, (id)kIOSurfaceBytesPerRow: @(n), (id)kIOSurfaceAllocSize: @(n), (id)kIOSurfacePixelFormat: @0});
}
static int compile(NSString *d)
{
    void *h = dlopen("/System/Library/PrivateFrameworks/ANECompiler.framework/ANECompiler", RTLD_NOW);
    int (*make)(NSDictionary *, NSDictionary *, void (^)(uint32_t, NSDictionary *)) = h ? dlsym(h, "ANECCompile") : NULL;
    if (!make) return puts("no compiler"), 1;
    d = [d.stringByStandardizingPath stringByAppendingString:@"/"];
    return make(@{@"InputNetworks": @[@{@"NetworkSourceFileName": @"model.mil", @"NetworkSourcePath": d}], @"OutputFilePath": d, @"OutputFileName": @"model.hwx"},
                @{@"TargetArchitecture": @"h17g"}, ^(uint32_t s, NSDictionary *x) { (void)x; if (s) printf("compiler: %x\n", s); });
}
static int run(NSString *d, size_t n)
{
    NSError *e = nil;
    NSFileManager *files = NSFileManager.defaultManager;
    NSData *(^get)(NSString *) = ^(NSString *f) { return [NSData dataWithContentsOfFile:[d stringByAppendingPathComponent:f]]; };
    NSData *mil = get(@"model.mil"), *in = get(@"input.bin"), *w = get(@"weights/weight.bin");
    dlopen("/System/Library/PrivateFrameworks/AppleNeuralEngine.framework/AppleNeuralEngine", RTLD_NOW);
    Class D = NSClassFromString(@"_ANEInMemoryModelDescriptor"), M = NSClassFromString(@"_ANEInMemoryModel"), R = NSClassFromString(@"_ANERequest"), O = NSClassFromString(@"_ANEIOSurfaceObject");
    if (!mil || !in || !D || !M || !R || !O) return puts("no engine"), 1;
    id desc = ((id(*)(id, SEL, id, id, id))objc_msgSend)(D, SEL_("modelWithMILText:weights:optionsPlist:"), mil, w ? @{@"@model_path/weights/weight.bin": @{@"offset": @0, @"data": w}} : @{}, nil);
    id m = ((id(*)(id, SEL, id))objc_msgSend)(M, SEL_("inMemoryModelWithDescriptor:"), desc);
    NSString *t = [NSTemporaryDirectory() stringByAppendingPathComponent:((id(*)(id, SEL))objc_msgSend)(m, SEL_("hexStringIdentifier"))];
    [files createDirectoryAtPath:[t stringByAppendingPathComponent:@"weights"] withIntermediateDirectories:YES attributes:nil error:nil];
    [mil writeToFile:[t stringByAppendingPathComponent:@"model.mil"] atomically:YES], [w writeToFile:[t stringByAppendingPathComponent:@"weights/weight.bin"] atomically:YES];
    BOOL ok = YES;
    for (NSString *s in @[@"compileWithQoS:options:error:", @"loadWithQoS:options:error:"])
        ok = ok && ((BOOL(*)(id, SEL, unsigned, id, NSError **))objc_msgSend)(m, NSSelectorFromString(s), 21, @{}, &e);
    IOSurfaceRef a = surface(in.length), b = surface(n);
    IOSurfaceLock(a, 0, NULL), memcpy(IOSurfaceGetBaseAddress(a), in.bytes, in.length), IOSurfaceUnlock(a, 0, NULL);
    id (*wrap)(id, SEL, IOSurfaceRef) = (void *)objc_msgSend;
    id r = ((id(*)(id, SEL, id, id, id, id, id, id, id))objc_msgSend)(R, SEL_("requestWithInputs:inputIndices:outputs:outputIndices:weightsBuffer:perfStats:procedureIndex:"),
        @[wrap(O, SEL_("objectWithIOSurface:"), a)], @[@0], @[wrap(O, SEL_("objectWithIOSurface:"), b)], @[@0], nil, nil, @0);
    double t0 = 0;
    for (int i = 0; i < 51 && ok; i++) {
        if (i == 1) t0 = CFAbsoluteTimeGetCurrent();
        ok = ((BOOL(*)(id, SEL, unsigned, id, id, NSError **))objc_msgSend)(m, SEL_("evaluateWithQoS:options:request:error:"), 21, @{}, r, &e);
    }
    const unsigned us = (unsigned)((CFAbsoluteTimeGetCurrent() - t0) * 1e6 / 50);
    if (ok) {
        IOSurfaceLock(b, kIOSurfaceLockReadOnly, NULL);
        ok = [[NSData dataWithBytes:IOSurfaceGetBaseAddress(b) length:n] writeToFile:[d stringByAppendingPathComponent:@"expected.bin"] atomically:YES];
        IOSurfaceUnlock(b, kIOSurfaceLockReadOnly, NULL);
        ((BOOL(*)(id, SEL, unsigned, NSError **))objc_msgSend)(m, SEL_("unloadWithQoS:error:"), 21, nil);
        printf("%u\n", us);
    } else printf("%s\n", e.localizedDescription.UTF8String ?: "failed");
    ((void(*)(id, SEL))objc_msgSend)(m, SEL_("purgeCompiledModel"));
    [files removeItemAtPath:t error:nil];
    return !ok;
}
int main(int c, char **v)
{
    @autoreleasepool {
        if (c == 3 && !strcmp(v[1], "compile")) return compile(@(v[2]));
        if (c == 4 && !strcmp(v[1], "run")) return run(@(v[2]), strtoul(v[3], NULL, 10));
        return 2;
    }
}
