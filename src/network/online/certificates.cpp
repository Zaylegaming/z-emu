// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <openssl/bio.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <root_certificates.h>
#include "network/online/certificates.h"
#ifdef _WIN32
#include <httplib.h>
#endif

namespace Network {

X509_STORE* CreateCertificateStore() {
    X509_STORE* store = X509_STORE_new();
    BIO* bio = BIO_new_mem_buf(ROOT_CERTIFICATES, sizeof(ROOT_CERTIFICATES) - 1);
    while (X509* certificate = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr)) {
        X509_STORE_add_cert(store, certificate);
        X509_free(certificate);
    }
    BIO_free(bio);
#ifdef _WIN32
    // Some antivirus programs read the encrypted traffic, and add their own certificate there.
    httplib::detail::load_system_certs_on_windows(store);
#endif
    return store;
}

} // namespace Network
