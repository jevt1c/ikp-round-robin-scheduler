#include "HashMap.h"

#include <stdlib.h>

HashMap::HashMap()
    : buckets_(NULL), bucketCount_(0), count_(0)
{
}

bool HashMap::Init(size_t initialBuckets)
{
    if (initialBuckets == 0)
        return false;

    buckets_ = (Node**)calloc(initialBuckets, sizeof(Node*)); /* calloc nulira: sve liste prazne */
    if (buckets_ == NULL)
        return false;

    bucketCount_ = initialBuckets;
    count_ = 0;
    return true;
}

void HashMap::Destroy()
{
    for (size_t i = 0; i < bucketCount_; i++)
    {
        Node* n = buckets_[i];
        while (n != NULL)
        {
            Node* next = n->next;
            free(n);
            n = next;
        }
    }
    free(buckets_);
    buckets_ = NULL;
    bucketCount_ = 0;
    count_ = 0;
}

size_t HashMap::IndexOf(uint32_t key, size_t bucketCount) const
{
    /* Knuth-ovo multiplikativno hesiranje: mnozenje mesa bitove kljuca.
       Nizi bitovi proizvoda zavise samo od nizih bitova kljuca, pa se visi
       bitovi XOR-om spuste nadole; tek onda se uzima ostatak deljenja. */
    uint32_t h = key * 2654435761u;
    h ^= h >> 16;
    return (size_t)h % bucketCount;
}

bool HashMap::Put(uint32_t key, void* value)
{
    if (value == NULL)
        return false;

    size_t idx = IndexOf(key, bucketCount_);
    for (Node* n = buckets_[idx]; n != NULL; n = n->next)
    {
        if (n->key == key)
        {
            n->value = value;
            return true;
        }
    }

    /* Novi kljuc: prvo proveri popunjenost (75%), pa ubaci na pocetak liste. */
    if ((count_ + 1) * 4 > bucketCount_ * 3)
    {
        if (!Rehash())
            return false;
        idx = IndexOf(key, bucketCount_);
    }

    Node* node = (Node*)malloc(sizeof(Node));
    if (node == NULL)
        return false;

    node->key = key;
    node->value = value;
    node->next = buckets_[idx];
    buckets_[idx] = node;
    count_++;
    return true;
}

void* HashMap::Get(uint32_t key) const
{
    for (Node* n = buckets_[IndexOf(key, bucketCount_)]; n != NULL; n = n->next)
    {
        if (n->key == key)
            return n->value;
    }
    return NULL;
}

void* HashMap::Remove(uint32_t key)
{
    size_t idx = IndexOf(key, bucketCount_);
    Node* prev = NULL;
    for (Node* n = buckets_[idx]; n != NULL; prev = n, n = n->next)
    {
        if (n->key == key)
        {
            if (prev == NULL)
                buckets_[idx] = n->next; /* brise se glava liste */
            else
                prev->next = n->next;

            void* value = n->value;
            free(n);
            count_--;
            return value;
        }
    }
    return NULL;
}

void HashMap::ForEach(Visitor visitor, void* context) const
{
    for (size_t i = 0; i < bucketCount_; i++)
    {
        for (Node* n = buckets_[i]; n != NULL; n = n->next)
            visitor(n->key, n->value, context);
    }
}

bool HashMap::Rehash()
{
    size_t newCount = bucketCount_ * 2;
    Node** newBuckets = (Node**)calloc(newCount, sizeof(Node*));
    if (newBuckets == NULL)
        return false;

    /* Postojeci cvorovi se samo prevezu u novu tabelu. */
    for (size_t i = 0; i < bucketCount_; i++)
    {
        Node* n = buckets_[i];
        while (n != NULL)
        {
            Node* next = n->next;
            size_t idx = IndexOf(n->key, newCount);
            n->next = newBuckets[idx];
            newBuckets[idx] = n;
            n = next;
        }
    }

    free(buckets_);
    buckets_ = newBuckets;
    bucketCount_ = newCount;
    return true;
}
