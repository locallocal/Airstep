// File-based macOS Keychain. Each provider uses its own generic password.
#import <Foundation/Foundation.h>
#import <Security/Security.h>

int air_credential(const char *name, const uint8_t *key, size_t count, uint8_t *out, size_t capacity) {
    @autoreleasepool {
        NSDictionary *query = @{
            (__bridge id)kSecClass:(__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService:@"local.airstep.rust.desktop.api",
            (__bridge id)kSecAttrAccount:[NSString stringWithUTF8String:name]
        };
        NSMutableDictionary *params = [query mutableCopy];
        if (count) {
            NSDictionary *update = @{(__bridge id)kSecValueData:[NSData dataWithBytes:key length:count]};
            [params addEntriesFromDictionary:update];
            [params setObject:@"Airstep API Key" forKey:(__bridge id)kSecAttrLabel];
            OSStatus result = SecItemAdd((__bridge CFDictionaryRef)params,NULL);
            if (result==errSecDuplicateItem)
                result = SecItemUpdate((__bridge CFDictionaryRef)query,(__bridge CFDictionaryRef)update);
            return result==errSecSuccess ? 0 : -1;
        }
        params[(__bridge id)kSecReturnData] = @YES;
        params[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
        CFTypeRef raw = NULL;
        OSStatus status = SecItemCopyMatching((__bridge CFDictionaryRef)params,&raw);
        NSData *data = CFBridgingRelease(raw);
        if (status==errSecItemNotFound) return 0;
        if (status!=errSecSuccess || ![data isKindOfClass:NSData.class] ||
            !data.length || data.length>capacity) return -1;
        [data getBytes:out length:data.length];
        return (int)data.length;
    }
}
