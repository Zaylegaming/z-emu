// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

using X509_STORE = struct x509_store_st;

namespace Network {

/// Creates a store with the certificates that Z Emu trusts. The caller has to free it, or to give
/// it to an SSL_CTX.
X509_STORE* CreateCertificateStore();

} // namespace Network
