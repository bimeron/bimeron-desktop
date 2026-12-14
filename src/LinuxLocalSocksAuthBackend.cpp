// Include GLib before Qt introduces its signals macro.
#include <libsecret/secret.h>
#include "LinuxLocalSocksAuthBackend.h"

namespace {
const SecretSchema schema = {
    "org.bimeron.Desktop.LocalSocksAuth", SECRET_SCHEMA_NONE,
    {{"item", SECRET_SCHEMA_ATTRIBUTE_STRING}}
};
}

bool LinuxSecretService::store(const QByteArray &id, const QByteArray &value) {
    return secret_password_store_sync(&schema, SECRET_COLLECTION_DEFAULT, "Bimeron SOCKS",
                                      value.constData(), nullptr, nullptr, "item", id.constData(), nullptr);
}

QByteArray LinuxSecretService::lookup(const QByteArray &id) {
    gchar *value = secret_password_lookup_sync(&schema, nullptr, nullptr, "item", id.constData(), nullptr);
    QByteArray result(value);
    secret_password_free(value);
    return result;
}

bool LinuxSecretService::remove(const QByteArray &id) {
    // Search includes locked items. Report success only after deleting every match.
    GError *error = nullptr;
    GList *items = secret_password_search_sync(&schema, SECRET_SEARCH_ALL, nullptr, &error,
                                               "item", id.constData(), nullptr);
    for (GList *node = items; node && !error; node = node->next) {
        if (!secret_item_delete_sync(SECRET_ITEM(node->data), nullptr, &error)) {
            g_clear_error(&error);
            g_list_free_full(items, g_object_unref);
            return false;
        }
    }
    g_list_free_full(items, g_object_unref);
    const bool ok = !error;
    g_clear_error(&error);
    return ok;
}
