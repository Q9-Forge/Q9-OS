// Store one Q9 vault key per pinned SSH host. The read command is used only
// with its stdout connected to the Studio broker's private pipe.
import Foundation
import Security

func fail(_ message: String) -> Never {
    FileHandle.standardError.write(Data((message + "\n").utf8))
    exit(1)
}

guard CommandLine.arguments.count == 3 else { fail("Usage: btkeychain enroll|read HOST_FINGERPRINT") }
let action = CommandLine.arguments[1]
let account = CommandLine.arguments[2]
guard account.hasPrefix("SHA256:"), action == "enroll" || action == "read"
else { fail("Expected a pinned SSH SHA256 fingerprint") }
if action == "read" && isatty(STDOUT_FILENO) != 0 {
    fail("The key requires a private pipe")
}

_ = SecKeychainSetUserInteractionAllowed(false)
let query: [String: Any] = [
    kSecClass as String: kSecClassGenericPassword,
    kSecAttrService as String: "org.q9os.bluetooth-vault",
    kSecAttrAccount as String: account,
    kSecAttrSynchronizable as String: false
]
var search = query
search[kSecReturnData as String] = true
search[kSecMatchLimit as String] = kSecMatchLimitOne
var item: CFTypeRef?
let result = SecItemCopyMatching(search as CFDictionary, &item)
if result == errSecSuccess {
    guard let data = item as? Data, data.count == 32 else { fail("Unexpected Q9 vault key length") }
    if action == "read" {
        FileHandle.standardOutput.write(data)
    }
} else if action == "enroll" && result == errSecItemNotFound {
    var key = Data(count: 32)
    let randomStatus = key.withUnsafeMutableBytes { buffer in
        SecRandomCopyBytes(kSecRandomDefault, buffer.count, buffer.baseAddress!)
    }
    guard randomStatus == errSecSuccess else { fail("Key generation failed") }
    var entry = query
    entry[kSecValueData as String] = key
    let addStatus = SecItemAdd(entry as CFDictionary, nil)
    key.resetBytes(in: 0..<key.count)
    guard addStatus == errSecSuccess else { fail("Could not enroll the Keychain item (\(addStatus))") }
} else {
    fail("Could not read the Q9 vault key (\(result))")
}
