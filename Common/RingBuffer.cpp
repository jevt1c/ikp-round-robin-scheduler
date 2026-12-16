#include "RingBuffer.h"

#include <stdlib.h>
#include <string.h>

RingBuffer::RingBuffer()
    : data_(NULL), elemSize_(0), capacity_(0), head_(0), tail_(0), count_(0)
{
}

bool RingBuffer::Init(size_t elemSize, size_t initialCapacity)
{
    if (elemSize == 0 || initialCapacity == 0)
        return false;

    data_ = (char*)malloc(elemSize * initialCapacity);
    if (data_ == NULL)
        return false;

    elemSize_ = elemSize;
    capacity_ = initialCapacity;
    head_ = 0;
    tail_ = 0;
    count_ = 0;
    return true;
}

void RingBuffer::Destroy()
{
    free(data_);
    data_ = NULL;
    capacity_ = 0;
    head_ = 0;
    tail_ = 0;
    count_ = 0;
}

bool RingBuffer::Push(const void* elem)
{
    if (count_ == capacity_ && !Grow())
        return false;

    memcpy(data_ + tail_ * elemSize_, elem, elemSize_);
    tail_ = (tail_ + 1) % capacity_;
    count_++;
    return true;
}

bool RingBuffer::Pop(void* out)
{
    if (count_ == 0)
        return false;

    memcpy(out, data_ + head_ * elemSize_, elemSize_);
    head_ = (head_ + 1) % capacity_;
    count_--;
    return true;
}

bool RingBuffer::Grow()
{
    size_t newCapacity = capacity_ * 2;
    char* newData = (char*)malloc(newCapacity * elemSize_);
    if (newData == NULL)
        return false;

    /* Bafer je pun, pa elementi idu od head_ do kraja niza,
       a ostatak od pocetka niza do tail_ (ako je red presao preko kraja). */
    size_t firstPart = capacity_ - head_;
    size_t secondPart = count_ - firstPart;

    memcpy(newData, data_ + head_ * elemSize_, firstPart * elemSize_);
    memcpy(newData + firstPart * elemSize_, data_, secondPart * elemSize_);

    free(data_);
    data_ = newData;
    capacity_ = newCapacity;
    head_ = 0;
    tail_ = count_;
    return true;
}
