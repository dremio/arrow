// Licensed to the Apache Software Foundation (ASF) under one
// or more contributor license agreements.  See the NOTICE file
// distributed with this work for additional information
// regarding copyright ownership.  The ASF licenses this file
// to you under the Apache License, Version 2.0 (the
// "License"); you may not use this file except in compliance
// with the License.  You may obtain a copy of the License at
//
//   http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing,
// software distributed under the License is distributed on an
// "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
// KIND, either express or implied.  See the License for the
// specific language governing permissions and limitations
// under the License.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <ostream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "arrow/testing/gtest_compat.h"
#include "arrow/util/config.h"
#include "arrow/util/ubsan.h"

#include "parquet/arrow/schema.h"
#include "parquet/column_reader.h"
#include "parquet/column_writer.h"
#include "parquet/file_reader.h"
#include "parquet/file_writer.h"
#include "parquet/metadata.h"
#include "parquet/page_index.h"
#include "parquet/platform.h"
#include "parquet/statistics.h"
#include "parquet/test_util.h"
#include "parquet/thrift_internal.h"
#include "parquet/types.h"

namespace parquet {

using schema::GroupNode;
using schema::NodePtr;
using schema::PrimitiveNode;
using ::testing::ElementsAre;

namespace test {

template <typename TestType>
class TestSerialize : public PrimitiveTypedTest<TestType> {
 public:
  void SetUp() {
    num_columns_ = 4;
    num_rowgroups_ = 4;
    rows_per_rowgroup_ = 50;
    rows_per_batch_ = 10;
    this->SetUpSchema(Repetition::OPTIONAL, num_columns_);
  }

 protected:
  int num_columns_;
  int num_rowgroups_;
  int rows_per_rowgroup_;
  int rows_per_batch_;

  void FileSerializeTest(Compression::type codec_type) {
    FileSerializeTest(codec_type, codec_type);
  }

  void FileSerializeTest(Compression::type codec_type,
                         Compression::type expected_codec_type) {
    auto sink = CreateOutputStream();
    auto gnode = std::static_pointer_cast<GroupNode>(this->node_);

    WriterProperties::Builder prop_builder;

    for (int i = 0; i < num_columns_; ++i) {
      prop_builder.compression(this->schema_.Column(i)->name(), codec_type);
    }
    std::shared_ptr<WriterProperties> writer_properties = prop_builder.build();

    auto file_writer = ParquetFileWriter::Open(sink, gnode, writer_properties);
    this->GenerateData(rows_per_rowgroup_);
    for (int rg = 0; rg < num_rowgroups_ / 2; ++rg) {
      RowGroupWriter* row_group_writer;
      row_group_writer = file_writer->AppendRowGroup();
      EXPECT_EQ(rows_per_rowgroup_ * rg, file_writer->num_rows());
      for (int col = 0; col < num_columns_; ++col) {
        auto column_writer =
            static_cast<TypedColumnWriter<TestType>*>(row_group_writer->NextColumn());
        column_writer->WriteBatch(rows_per_rowgroup_, this->def_levels_.data(), nullptr,
                                  this->values_ptr_);
        column_writer->Close();
        // Ensure column() API which is specific to BufferedRowGroup cannot be called
        ASSERT_THROW(row_group_writer->column(col), ParquetException);
      }
      EXPECT_EQ(0, row_group_writer->total_compressed_bytes());
      EXPECT_NE(0, row_group_writer->total_bytes_written());
      EXPECT_NE(0, row_group_writer->total_compressed_bytes_written());
      row_group_writer->Close();
      EXPECT_EQ(0, row_group_writer->total_compressed_bytes());
      EXPECT_NE(0, row_group_writer->total_bytes_written());
      EXPECT_NE(0, row_group_writer->total_compressed_bytes_written());
    }
    // Write half BufferedRowGroups
    for (int rg = 0; rg < num_rowgroups_ / 2; ++rg) {
      RowGroupWriter* row_group_writer;
      row_group_writer = file_writer->AppendBufferedRowGroup();
      EXPECT_EQ(rows_per_rowgroup_ * (rg + num_rowgroups_ / 2), file_writer->num_rows());
      for (int batch = 0; batch < (rows_per_rowgroup_ / rows_per_batch_); ++batch) {
        for (int col = 0; col < num_columns_; ++col) {
          auto column_writer =
              static_cast<TypedColumnWriter<TestType>*>(row_group_writer->column(col));
          column_writer->WriteBatch(
              rows_per_batch_, this->def_levels_.data() + (batch * rows_per_batch_),
              nullptr, this->values_ptr_ + (batch * rows_per_batch_));
          // Ensure NextColumn() API which is specific to RowGroup cannot be called
          ASSERT_THROW(row_group_writer->NextColumn(), ParquetException);
        }
      }
      // total_compressed_bytes() may equal to 0 if no dictionary enabled and no buffered
      // values.
      EXPECT_EQ(0, row_group_writer->total_bytes_written());
      EXPECT_EQ(0, row_group_writer->total_compressed_bytes_written());
      for (int col = 0; col < num_columns_; ++col) {
        auto column_writer =
            static_cast<TypedColumnWriter<TestType>*>(row_group_writer->column(col));
        column_writer->Close();
      }
      row_group_writer->Close();
      EXPECT_EQ(0, row_group_writer->total_compressed_bytes());
      EXPECT_NE(0, row_group_writer->total_bytes_written());
      EXPECT_NE(0, row_group_writer->total_compressed_bytes_written());
    }
    file_writer->Close();

    PARQUET_ASSIGN_OR_THROW(auto buffer, sink->Finish());

    int num_rows_ = num_rowgroups_ * rows_per_rowgroup_;

    auto source = std::make_shared<::arrow::io::BufferReader>(buffer);
    auto file_reader = ParquetFileReader::Open(source);
    ASSERT_EQ(num_columns_, file_reader->metadata()->num_columns());
    ASSERT_EQ(num_rowgroups_, file_reader->metadata()->num_row_groups());
    ASSERT_EQ(num_rows_, file_reader->metadata()->num_rows());

    for (int rg = 0; rg < num_rowgroups_; ++rg) {
      auto rg_reader = file_reader->RowGroup(rg);
      auto rg_metadata = rg_reader->metadata();
      ASSERT_EQ(num_columns_, rg_metadata->num_columns());
      ASSERT_EQ(rows_per_rowgroup_, rg_metadata->num_rows());
      // Check that the specified compression was actually used.
      ASSERT_EQ(expected_codec_type, rg_metadata->ColumnChunk(0)->compression());

      const int64_t total_byte_size = rg_metadata->total_byte_size();
      const int64_t total_compressed_size = rg_metadata->total_compressed_size();
      if (expected_codec_type == Compression::UNCOMPRESSED) {
        ASSERT_EQ(total_byte_size, total_compressed_size);
      } else {
        ASSERT_NE(total_byte_size, total_compressed_size);
      }

      int64_t total_column_byte_size = 0;
      int64_t total_column_compressed_size = 0;

      for (int i = 0; i < num_columns_; ++i) {
        int64_t values_read;
        ASSERT_FALSE(rg_metadata->ColumnChunk(i)->has_index_page());
        total_column_byte_size += rg_metadata->ColumnChunk(i)->total_uncompressed_size();
        total_column_compressed_size +=
            rg_metadata->ColumnChunk(i)->total_compressed_size();

        std::vector<int16_t> def_levels_out(rows_per_rowgroup_);
        std::vector<int16_t> rep_levels_out(rows_per_rowgroup_);
        auto col_reader =
            std::static_pointer_cast<TypedColumnReader<TestType>>(rg_reader->Column(i));
        this->SetupValuesOut(rows_per_rowgroup_);
        col_reader->ReadBatch(rows_per_rowgroup_, def_levels_out.data(),
                              rep_levels_out.data(), this->values_out_ptr_, &values_read);
        this->SyncValuesOut();
        ASSERT_EQ(rows_per_rowgroup_, values_read);
        ASSERT_EQ(this->values_, this->values_out_);
        ASSERT_EQ(this->def_levels_, def_levels_out);
      }

      ASSERT_EQ(total_byte_size, total_column_byte_size);
      ASSERT_EQ(total_compressed_size, total_column_compressed_size);
    }
  }

  void UnequalNumRows(int64_t max_rows, const std::vector<int64_t> rows_per_column) {
    auto sink = CreateOutputStream();
    auto gnode = std::static_pointer_cast<GroupNode>(this->node_);

    std::shared_ptr<WriterProperties> props = WriterProperties::Builder().build();

    auto file_writer = ParquetFileWriter::Open(sink, gnode, props);

    RowGroupWriter* row_group_writer;
    row_group_writer = file_writer->AppendRowGroup();

    this->GenerateData(max_rows);
    for (int col = 0; col < num_columns_; ++col) {
      auto column_writer =
          static_cast<TypedColumnWriter<TestType>*>(row_group_writer->NextColumn());
      column_writer->WriteBatch(rows_per_column[col], this->def_levels_.data(), nullptr,
                                this->values_ptr_);
      column_writer->Close();
    }
    row_group_writer->Close();
    file_writer->Close();
  }

  void UnequalNumRowsBuffered(int64_t max_rows,
                              const std::vector<int64_t> rows_per_column) {
    auto sink = CreateOutputStream();
    auto gnode = std::static_pointer_cast<GroupNode>(this->node_);

    std::shared_ptr<WriterProperties> props = WriterProperties::Builder().build();

    auto file_writer = ParquetFileWriter::Open(sink, gnode, props);

    RowGroupWriter* row_group_writer;
    row_group_writer = file_writer->AppendBufferedRowGroup();

    this->GenerateData(max_rows);
    for (int col = 0; col < num_columns_; ++col) {
      auto column_writer =
          static_cast<TypedColumnWriter<TestType>*>(row_group_writer->column(col));
      column_writer->WriteBatch(rows_per_column[col], this->def_levels_.data(), nullptr,
                                this->values_ptr_);
      column_writer->Close();
    }
    row_group_writer->Close();
    file_writer->Close();
  }

  void RepeatedUnequalRows() {
    // Optional and repeated, so definition and repetition levels
    this->SetUpSchema(Repetition::REPEATED);

    const int kNumRows = 100;
    this->GenerateData(kNumRows);

    auto sink = CreateOutputStream();
    auto gnode = std::static_pointer_cast<GroupNode>(this->node_);
    std::shared_ptr<WriterProperties> props = WriterProperties::Builder().build();
    auto file_writer = ParquetFileWriter::Open(sink, gnode, props);

    RowGroupWriter* row_group_writer;
    row_group_writer = file_writer->AppendRowGroup();

    this->GenerateData(kNumRows);

    std::vector<int16_t> definition_levels(kNumRows, 1);
    std::vector<int16_t> repetition_levels(kNumRows, 0);

    {
      auto column_writer =
          static_cast<TypedColumnWriter<TestType>*>(row_group_writer->NextColumn());
      column_writer->WriteBatch(kNumRows, definition_levels.data(),
                                repetition_levels.data(), this->values_ptr_);
      column_writer->Close();
    }

    definition_levels[1] = 0;
    repetition_levels[3] = 1;

    {
      auto column_writer =
          static_cast<TypedColumnWriter<TestType>*>(row_group_writer->NextColumn());
      column_writer->WriteBatch(kNumRows, definition_levels.data(),
                                repetition_levels.data(), this->values_ptr_);
      column_writer->Close();
    }
  }

  void ZeroRowsRowGroup() {
    auto sink = CreateOutputStream();
    auto gnode = std::static_pointer_cast<GroupNode>(this->node_);

    std::shared_ptr<WriterProperties> props = WriterProperties::Builder().build();

    auto file_writer = ParquetFileWriter::Open(sink, gnode, props);

    RowGroupWriter* row_group_writer;

    row_group_writer = file_writer->AppendRowGroup();
    for (int col = 0; col < num_columns_; ++col) {
      auto column_writer =
          static_cast<TypedColumnWriter<TestType>*>(row_group_writer->NextColumn());
      column_writer->Close();
    }
    row_group_writer->Close();

    row_group_writer = file_writer->AppendBufferedRowGroup();
    for (int col = 0; col < num_columns_; ++col) {
      auto column_writer =
          static_cast<TypedColumnWriter<TestType>*>(row_group_writer->column(col));
      column_writer->Close();
    }
    row_group_writer->Close();

    file_writer->Close();
  }
};

typedef ::testing::Types<Int32Type, Int64Type, Int96Type, FloatType, DoubleType,
                         BooleanType, ByteArrayType, FLBAType>
    TestTypes;

TYPED_TEST_SUITE(TestSerialize, TestTypes);

TYPED_TEST(TestSerialize, SmallFileUncompressed) {
  ASSERT_NO_FATAL_FAILURE(this->FileSerializeTest(Compression::UNCOMPRESSED));
}

TYPED_TEST(TestSerialize, TooFewRows) {
  std::vector<int64_t> num_rows = {100, 100, 100, 99};
  ASSERT_THROW(this->UnequalNumRows(100, num_rows), ParquetException);
  ASSERT_THROW(this->UnequalNumRowsBuffered(100, num_rows), ParquetException);
}

TYPED_TEST(TestSerialize, TooManyRows) {
  std::vector<int64_t> num_rows = {100, 100, 100, 101};
  ASSERT_THROW(this->UnequalNumRows(101, num_rows), ParquetException);
  ASSERT_THROW(this->UnequalNumRowsBuffered(101, num_rows), ParquetException);
}

TYPED_TEST(TestSerialize, ZeroRows) { ASSERT_NO_THROW(this->ZeroRowsRowGroup()); }

TYPED_TEST(TestSerialize, RepeatedTooFewRows) {
  ASSERT_THROW(this->RepeatedUnequalRows(), ParquetException);
}

#ifdef ARROW_WITH_SNAPPY
TYPED_TEST(TestSerialize, SmallFileSnappy) {
  ASSERT_NO_FATAL_FAILURE(this->FileSerializeTest(Compression::SNAPPY));
}
#endif

#ifdef ARROW_WITH_BROTLI
TYPED_TEST(TestSerialize, SmallFileBrotli) {
  ASSERT_NO_FATAL_FAILURE(this->FileSerializeTest(Compression::BROTLI));
}
#endif

#ifdef ARROW_WITH_ZLIB
TYPED_TEST(TestSerialize, SmallFileGzip) {
  ASSERT_NO_FATAL_FAILURE(this->FileSerializeTest(Compression::GZIP));
}
#endif

#ifdef ARROW_WITH_LZ4
TYPED_TEST(TestSerialize, SmallFileLz4) {
  ASSERT_NO_FATAL_FAILURE(this->FileSerializeTest(Compression::LZ4));
}

TYPED_TEST(TestSerialize, SmallFileLz4Hadoop) {
  ASSERT_NO_FATAL_FAILURE(this->FileSerializeTest(Compression::LZ4_HADOOP));
}
#endif

#ifdef ARROW_WITH_ZSTD
TYPED_TEST(TestSerialize, SmallFileZstd) {
  ASSERT_NO_FATAL_FAILURE(this->FileSerializeTest(Compression::ZSTD));
}
#endif

TEST(TestBufferedRowGroupWriter, DisabledDictionary) {
  // PARQUET-1706:
  // Wrong dictionary_page_offset when writing only data pages via BufferedPageWriter
  auto sink = CreateOutputStream();
  auto writer_props = parquet::WriterProperties::Builder().disable_dictionary()->build();
  schema::NodeVector fields;
  fields.push_back(
      PrimitiveNode::Make("col", parquet::Repetition::REQUIRED, parquet::Type::INT32));
  auto schema = std::static_pointer_cast<GroupNode>(
      GroupNode::Make("schema", Repetition::REQUIRED, fields));
  auto file_writer = parquet::ParquetFileWriter::Open(sink, schema, writer_props);
  auto rg_writer = file_writer->AppendBufferedRowGroup();
  auto col_writer = static_cast<Int32Writer*>(rg_writer->column(0));
  int value = 0;
  col_writer->WriteBatch(1, nullptr, nullptr, &value);
  rg_writer->Close();
  file_writer->Close();
  PARQUET_ASSIGN_OR_THROW(auto buffer, sink->Finish());

  auto source = std::make_shared<::arrow::io::BufferReader>(buffer);
  auto file_reader = ParquetFileReader::Open(source);
  ASSERT_EQ(1, file_reader->metadata()->num_row_groups());
  auto rg_reader = file_reader->RowGroup(0);
  ASSERT_EQ(1, rg_reader->metadata()->num_columns());
  ASSERT_EQ(1, rg_reader->metadata()->num_rows());
  ASSERT_FALSE(rg_reader->metadata()->ColumnChunk(0)->has_dictionary_page());
}

TEST(TestBufferedRowGroupWriter, MultiPageDisabledDictionary) {
  constexpr int kValueCount = 10000;
  constexpr int kPageSize = 16384;
  auto sink = CreateOutputStream();
  auto writer_props = parquet::WriterProperties::Builder()
                          .disable_dictionary()
                          ->data_pagesize(kPageSize)
                          ->build();
  schema::NodeVector fields;
  fields.push_back(
      PrimitiveNode::Make("col", parquet::Repetition::REQUIRED, parquet::Type::INT32));
  auto schema = std::static_pointer_cast<GroupNode>(
      GroupNode::Make("schema", Repetition::REQUIRED, fields));
  auto file_writer = parquet::ParquetFileWriter::Open(sink, schema, writer_props);
  auto rg_writer = file_writer->AppendBufferedRowGroup();
  auto col_writer = static_cast<Int32Writer*>(rg_writer->column(0));
  std::vector<int32_t> values_in;
  for (int i = 0; i < kValueCount; ++i) {
    values_in.push_back((i % 100) + 1);
  }
  col_writer->WriteBatch(kValueCount, nullptr, nullptr, values_in.data());
  rg_writer->Close();
  file_writer->Close();
  PARQUET_ASSIGN_OR_THROW(auto buffer, sink->Finish());

  auto source = std::make_shared<::arrow::io::BufferReader>(buffer);
  auto file_reader = ParquetFileReader::Open(source);
  auto file_metadata = file_reader->metadata();
  ASSERT_EQ(1, file_reader->metadata()->num_row_groups());
  std::vector<int32_t> values_out(kValueCount);
  for (int r = 0; r < file_metadata->num_row_groups(); ++r) {
    auto rg_reader = file_reader->RowGroup(r);
    ASSERT_EQ(1, rg_reader->metadata()->num_columns());
    ASSERT_EQ(kValueCount, rg_reader->metadata()->num_rows());
    int64_t total_values_read = 0;
    std::shared_ptr<parquet::ColumnReader> col_reader;
    ASSERT_NO_THROW(col_reader = rg_reader->Column(0));
    parquet::Int32Reader* int32_reader =
        static_cast<parquet::Int32Reader*>(col_reader.get());
    int64_t vn = kValueCount;
    int32_t* vx = values_out.data();
    while (int32_reader->HasNext()) {
      int64_t values_read;
      int32_reader->ReadBatch(vn, nullptr, nullptr, vx, &values_read);
      vn -= values_read;
      vx += values_read;
      total_values_read += values_read;
    }
    ASSERT_EQ(kValueCount, total_values_read);
    ASSERT_EQ(values_in, values_out);
  }
}

TEST(ParquetRoundtrip, AllNulls) {
  auto primitive_node =
      PrimitiveNode::Make("nulls", Repetition::OPTIONAL, nullptr, Type::INT32);
  schema::NodeVector columns({primitive_node});

  auto root_node = GroupNode::Make("root", Repetition::REQUIRED, columns, nullptr);

  auto sink = CreateOutputStream();

  auto file_writer =
      ParquetFileWriter::Open(sink, std::static_pointer_cast<GroupNode>(root_node));
  auto row_group_writer = file_writer->AppendRowGroup();
  auto column_writer = static_cast<Int32Writer*>(row_group_writer->NextColumn());

  int32_t values[3];
  int16_t def_levels[] = {0, 0, 0};

  column_writer->WriteBatch(3, def_levels, nullptr, values);

  column_writer->Close();
  row_group_writer->Close();
  file_writer->Close();

  ReaderProperties props = default_reader_properties();
  props.enable_buffered_stream();
  PARQUET_ASSIGN_OR_THROW(auto buffer, sink->Finish());

  auto source = std::make_shared<::arrow::io::BufferReader>(buffer);
  auto file_reader = ParquetFileReader::Open(source, props);
  auto row_group_reader = file_reader->RowGroup(0);
  auto column_reader = std::static_pointer_cast<Int32Reader>(row_group_reader->Column(0));

  int64_t values_read;
  def_levels[0] = -1;
  def_levels[1] = -1;
  def_levels[2] = -1;
  column_reader->ReadBatch(3, def_levels, nullptr, values, &values_read);
  EXPECT_THAT(def_levels, ElementsAre(0, 0, 0));
}

TEST(TestFileWriter, RejectsUnknownOrderBeforeWriting) {
  auto leaf = std::static_pointer_cast<schema::PrimitiveNode>(schema::Float("f"));
  leaf->SetColumnOrder(ColumnOrder::unknown_);
  auto schema = std::static_pointer_cast<GroupNode>(
      GroupNode::Make("schema", Repetition::REQUIRED, {leaf}));
  auto sink = CreateOutputStream();

  EXPECT_THROW(ParquetFileWriter::Open(sink, schema), ParquetException);
  EXPECT_EQ(0, sink->Tell().ValueOrDie());
}

TEST(TestFileWriter, WritesMissingOrderAsTypeDefined) {
  auto leaf = std::static_pointer_cast<schema::PrimitiveNode>(schema::Float("f"));
  leaf->SetColumnOrder(ColumnOrder::undefined_);
  auto schema = std::static_pointer_cast<GroupNode>(
      GroupNode::Make("schema", Repetition::REQUIRED, {leaf}));
  auto sink = CreateOutputStream();
  auto writer = ParquetFileWriter::Open(sink, schema);
  auto row_group = writer->AppendRowGroup();
  auto column = static_cast<FloatWriter*>(row_group->NextColumn());
  const float value = 0.0f;
  const int16_t definition_level = 1;
  column->WriteBatch(1, &definition_level, /*rep_levels=*/nullptr, &value);
  writer->Close();

  EXPECT_EQ(ColumnOrder::UNDEFINED, leaf->column_order().get_order());
  auto metadata = writer->metadata();
  EXPECT_EQ(ColumnOrder::TYPE_DEFINED_ORDER,
            metadata->schema()->Column(0)->column_order().get_order());
  const auto stats = std::static_pointer_cast<FloatStatistics>(
      metadata->RowGroup(0)->ColumnChunk(0)->statistics());
  ASSERT_NE(nullptr, stats);
  EXPECT_EQ(0, stats->nan_count());
  EXPECT_TRUE(std::signbit(stats->min()));
  EXPECT_FALSE(std::signbit(stats->max()));
}

TEST(TestFileWriter, FloatingPointColumnOrder) {
  auto arrow_schema = ::arrow::schema({::arrow::field("float", ::arrow::float32()),
                                       ::arrow::field("double", ::arrow::float64()),
                                       ::arrow::field("float16", ::arrow::float16()),
                                       ::arrow::field("int", ::arrow::int32())});

  auto assert_type_lengths = [](const SchemaDescriptor* schema) {
    ASSERT_EQ(-1, schema->Column(0)->type_length());
    ASSERT_EQ(-1, schema->Column(1)->type_length());
    ASSERT_EQ(2, schema->Column(2)->type_length());
    ASSERT_EQ(-1, schema->Column(3)->type_length());
  };

  auto properties = WriterProperties::Builder().build();
  std::shared_ptr<SchemaDescriptor> ieee_parquet_schema;
  ASSERT_NO_THROW(PARQUET_THROW_NOT_OK(arrow::ToParquetSchema(
      arrow_schema.get(), *properties,
      *ArrowWriterProperties::Builder()
           .floating_point_column_order(ColumnOrder::IEEE_754_TOTAL_ORDER)
           ->build(),
      &ieee_parquet_schema)));
  std::shared_ptr<SchemaDescriptor> type_parquet_schema;
  ASSERT_NO_THROW(PARQUET_THROW_NOT_OK(arrow::ToParquetSchema(
      arrow_schema.get(), *properties,
      *ArrowWriterProperties::Builder()
           .floating_point_column_order(ColumnOrder::TYPE_DEFINED_ORDER)
           ->build(),
      &type_parquet_schema)));

  auto write_schema = [&](const std::shared_ptr<SchemaDescriptor>& parquet_schema) {
    auto schema = std::static_pointer_cast<GroupNode>(parquet_schema->schema_root());
    auto sink = CreateOutputStream();
    auto writer = ParquetFileWriter::Open(sink, schema, properties);
    assert_type_lengths(writer->schema());
    writer->Close();
    auto writer_metadata = writer->metadata();
    PARQUET_ASSIGN_OR_THROW(auto buffer, sink->Finish());
    auto file_metadata =
        ParquetFileReader::Open(
            std::make_shared<::arrow::io::BufferReader>(std::move(buffer)))
            ->metadata();
    return std::pair{std::move(writer_metadata), std::move(file_metadata)};
  };

  auto assert_orders = [](const SchemaDescriptor* schema,
                          ColumnOrder::type floating_point_order) {
    for (int column_index = 0; column_index < 3; ++column_index) {
      ASSERT_EQ(floating_point_order,
                schema->Column(column_index)->column_order().get_order());
    }
    ASSERT_EQ(ColumnOrder::TYPE_DEFINED_ORDER,
              schema->Column(3)->column_order().get_order());
  };

  auto [ieee_writer, ieee_file] = write_schema(ieee_parquet_schema);
  assert_orders(ieee_writer->schema(), ColumnOrder::IEEE_754_TOTAL_ORDER);
  assert_orders(ieee_file->schema(), ColumnOrder::IEEE_754_TOTAL_ORDER);

  auto [type_writer, type_file] = write_schema(type_parquet_schema);
  assert_orders(type_writer->schema(), ColumnOrder::TYPE_DEFINED_ORDER);
  assert_orders(type_file->schema(), ColumnOrder::TYPE_DEFINED_ORDER);

  EXPECT_THROW_THAT([&]() { ieee_file->AppendRowGroups(*type_file); }, ParquetException,
                    ::testing::Property(
                        &ParquetException::what,
                        ::testing::HasSubstr("AppendRowGroups requires equal schemas.")));
}

// ----------------------------------------------------------------------
// IEEE 754 total order in the footer and the page index

template <typename T>
std::string EncodeFloatBits(T value) {
  return std::string(reinterpret_cast<const char*>(&value), sizeof(value));
}

// The page index of one column chunk, as plain values.
struct FloatPageIndex {
  std::vector<bool> null_pages;
  std::vector<std::string> min_values;
  std::vector<std::string> max_values;
  std::vector<int64_t> null_counts;
  std::vector<int64_t> nan_counts;

  bool operator==(const FloatPageIndex&) const = default;
};

void PrintTo(const FloatPageIndex& index, std::ostream* os) {
  *os << "{null_pages=" << ::testing::PrintToString(index.null_pages)
      << " min_values=" << ::testing::PrintToString(index.min_values)
      << " max_values=" << ::testing::PrintToString(index.max_values)
      << " null_counts=" << ::testing::PrintToString(index.null_counts)
      << " nan_counts=" << ::testing::PrintToString(index.nan_counts) << "}";
}

FloatPageIndex ReadFloatPageIndex(ParquetFileReader* reader, int row_group,
                                  int column) {
  auto index = reader->GetPageIndexReader()->RowGroup(row_group)->GetColumnIndex(column);
  if (index == nullptr) return {};
  std::vector<int64_t> nan_counts;
  if (auto counts = index->nan_counts()) {
    nan_counts.assign(counts->begin(), counts->end());
  }
  return {index->null_pages(), index->encoded_min_values(), index->encoded_max_values(),
          index->null_counts(), nan_counts};
}

// Chunk statistics of a FLOAT or DOUBLE column, as plain values.
struct FloatChunkStatistics {
  std::string min;
  std::string max;
  std::optional<int64_t> nan_count;
  int64_t null_count;
  int64_t num_values;

  bool operator==(const FloatChunkStatistics&) const = default;
};

void PrintTo(const FloatChunkStatistics& stats, std::ostream* os) {
  *os << "{min=" << ::testing::PrintToString(stats.min)
      << " max=" << ::testing::PrintToString(stats.max) << " nan_count="
      << (stats.nan_count ? std::to_string(*stats.nan_count) : "unset")
      << " null_count=" << stats.null_count << " num_values=" << stats.num_values << "}";
}

// The chunk statistics read through the encoded and the decoded statistics.
template <typename DType>
std::pair<FloatChunkStatistics, FloatChunkStatistics> ReadFloatChunkStatistics(
    const ColumnChunkMetaData& chunk) {
  auto encoded = chunk.encoded_statistics();
  auto decoded = std::static_pointer_cast<TypedStatistics<DType>>(chunk.statistics());
  return {FloatChunkStatistics{encoded->min(), encoded->max(), encoded->nan_count,
                               encoded->null_count, chunk.num_values() -
                                                        encoded->null_count},
          FloatChunkStatistics{EncodeFloatBits(decoded->min()),
                               EncodeFloatBits(decoded->max()), decoded->nan_count(),
                               decoded->null_count(), decoded->num_values()}};
}

template <typename DType>
void WriteFloatRows(RowGroupWriter* row_group, const std::vector<int16_t>& def_levels,
                    const std::vector<typename DType::c_type>& values) {
  auto writer = static_cast<TypedColumnWriter<DType>*>(row_group->NextColumn());
  writer->WriteBatch(static_cast<int64_t>(def_levels.size()), def_levels.data(),
                     /*rep_levels=*/nullptr, values.data());
}

std::shared_ptr<GroupNode> NullableFloatAndDoubleSchema() {
  auto float_node = std::static_pointer_cast<PrimitiveNode>(schema::Float("f"));
  auto double_node = std::static_pointer_cast<PrimitiveNode>(schema::Double("d"));
  float_node->SetColumnOrder(ColumnOrder::ieee_754_total_order_);
  double_node->SetColumnOrder(ColumnOrder::ieee_754_total_order_);
  return std::static_pointer_cast<GroupNode>(
      GroupNode::Make("schema", Repetition::REQUIRED, {float_node, double_node}));
}

template <typename DType>
void CheckFloatFooterRoundTrip(ParquetFileReader* reader, int column) {
  using T = typename DType::c_type;
  SCOPED_TRACE(column == 0 ? "FLOAT" : "DOUBLE");
  const T nan = std::numeric_limits<T>::quiet_NaN();
  const T negative_zero = -T{0};
  const T positive_zero = T{0};
  const T one = T{1};
  auto metadata = reader->metadata();
  ASSERT_EQ(ColumnOrder::IEEE_754_TOTAL_ORDER,
            metadata->schema()->Column(column)->column_order().get_order());

  // Row group 0: pages [NaN, null] and [-0.0, 1.0].
  const FloatChunkStatistics row_group_0{EncodeFloatBits(negative_zero),
                                         EncodeFloatBits(one), 1, 1, 3};
  auto [encoded_0, decoded_0] =
      ReadFloatChunkStatistics<DType>(*metadata->RowGroup(0)->ColumnChunk(column));
  EXPECT_EQ(row_group_0, encoded_0);
  EXPECT_EQ(row_group_0, decoded_0);
  EXPECT_EQ((FloatPageIndex{{false, false},
                            {EncodeFloatBits(nan), EncodeFloatBits(negative_zero)},
                            {EncodeFloatBits(nan), EncodeFloatBits(one)},
                            {1, 0},
                            {1, 0}}),
            ReadFloatPageIndex(reader, 0, column));

  // Row group 1: pages [null, null] and [NaN, +0.0].
  const FloatChunkStatistics row_group_1{EncodeFloatBits(positive_zero),
                                         EncodeFloatBits(positive_zero), 1, 2, 2};
  auto [encoded_1, decoded_1] =
      ReadFloatChunkStatistics<DType>(*metadata->RowGroup(1)->ColumnChunk(column));
  EXPECT_EQ(row_group_1, encoded_1);
  EXPECT_EQ(row_group_1, decoded_1);
  EXPECT_EQ((FloatPageIndex{{true, false},
                            {"", EncodeFloatBits(positive_zero)},
                            {"", EncodeFloatBits(positive_zero)},
                            {2, 0},
                            {0, 1}}),
            ReadFloatPageIndex(reader, 1, column));
}

TEST(TestFileWriter, FloatingPointStatisticsFooterRoundTrip) {
  // Dremio's native writer configuration: nullable FLOAT and DOUBLE, PLAIN,
  // no dictionary, IEEE 754 total order, here with 2 rows per page.
  auto properties = WriterProperties::Builder()
                        .disable_dictionary()
                        ->encoding(Encoding::PLAIN)
                        ->max_rows_per_page(2)
                        ->enable_write_page_index()
                        ->build();
  auto sink = CreateOutputStream();
  auto writer =
      ParquetFileWriter::Open(sink, NullableFloatAndDoubleSchema(), properties);
  const float float_nan = std::numeric_limits<float>::quiet_NaN();
  const double double_nan = std::numeric_limits<double>::quiet_NaN();
  // Row group 0: NaN, null, -0.0, 1.0.
  auto row_group = writer->AppendRowGroup();
  WriteFloatRows<FloatType>(row_group, {1, 0, 1, 1}, {float_nan, -0.0f, 1.0f});
  WriteFloatRows<DoubleType>(row_group, {1, 0, 1, 1}, {double_nan, -0.0, 1.0});
  // Row group 1: null, null, NaN, +0.0.
  row_group = writer->AppendRowGroup();
  WriteFloatRows<FloatType>(row_group, {0, 0, 1, 1}, {float_nan, 0.0f});
  WriteFloatRows<DoubleType>(row_group, {0, 0, 1, 1}, {double_nan, 0.0});
  writer->Close();

  PARQUET_ASSIGN_OR_THROW(auto buffer, sink->Finish());
  auto reader =
      ParquetFileReader::Open(std::make_shared<::arrow::io::BufferReader>(buffer));
  ASSERT_EQ(2, reader->metadata()->num_row_groups());
  CheckFloatFooterRoundTrip<FloatType>(reader.get(), 0);
  CheckFloatFooterRoundTrip<DoubleType>(reader.get(), 1);
}

TEST(TestFileWriter, FloatingPointSchemaFromFooter) {
  // Dremio's native writer takes the schema from a serialized footer. The column
  // orders it carries must reach the new footer and the statistics.
  auto write_file = [](std::shared_ptr<GroupNode> schema) {
    auto sink = CreateOutputStream();
    auto writer = ParquetFileWriter::Open(sink, std::move(schema));
    auto row_group = writer->AppendRowGroup();
    const std::vector<int16_t> def_levels{1, 1, 1};
    WriteFloatRows<FloatType>(row_group, def_levels,
                              {std::numeric_limits<float>::quiet_NaN(), 1.0f, -0.0f});
    WriteFloatRows<DoubleType>(row_group, def_levels,
                               {std::numeric_limits<double>::quiet_NaN(), 1.0, -0.0});
    writer->Close();
    return ParquetFileReader::Open(
               std::make_shared<::arrow::io::BufferReader>(sink->Finish().ValueOrDie()))
        ->metadata();
  };
  auto file_a = write_file(NullableFloatAndDoubleSchema());
  const std::string serialized = file_a->SerializeToString();
  auto footer = FileMetaData::Make(serialized.data(),
                                   static_cast<int64_t>(serialized.size()));
  auto file_b =
      write_file(std::static_pointer_cast<GroupNode>(footer->schema()->schema_root()));

  for (int column = 0; column < 2; ++column) {
    SCOPED_TRACE(column == 0 ? "FLOAT" : "DOUBLE");
    EXPECT_EQ(ColumnOrder::IEEE_754_TOTAL_ORDER,
              file_b->schema()->Column(column)->column_order().get_order());
    auto stats_a = file_a->RowGroup(0)->ColumnChunk(column)->encoded_statistics();
    auto stats_b = file_b->RowGroup(0)->ColumnChunk(column)->encoded_statistics();
    EXPECT_EQ(stats_a->min(), stats_b->min());
    EXPECT_EQ(stats_a->max(), stats_b->max());
    EXPECT_EQ(stats_a->nan_count, stats_b->nan_count);
    EXPECT_EQ(1, stats_b->nan_count);
  }
  EXPECT_EQ(EncodeFloatBits(-0.0f),
            file_b->RowGroup(0)->ColumnChunk(0)->encoded_statistics()->min());
  EXPECT_EQ(EncodeFloatBits(1.0),
            file_b->RowGroup(0)->ColumnChunk(1)->encoded_statistics()->max());
}

TEST(TestFileWriter, LegacyMinMaxOnlyForTypeDefinedFloat) {
  // Thrift min/max are the legacy signed-order fields: a type-defined float chunk
  // sets them, an IEEE chunk does not. Both set min_value/max_value.
  for (auto order :
       {ColumnOrder::TYPE_DEFINED_ORDER, ColumnOrder::IEEE_754_TOTAL_ORDER}) {
    SCOPED_TRACE(ColumnOrderToString(order));
    auto leaf = std::static_pointer_cast<PrimitiveNode>(schema::Double("d"));
    leaf->SetColumnOrder(ColumnOrder(order));
    auto sink = CreateOutputStream();
    auto writer = ParquetFileWriter::Open(
        sink, std::static_pointer_cast<GroupNode>(
                  GroupNode::Make("schema", Repetition::REQUIRED, {leaf})));
    WriteFloatRows<DoubleType>(writer->AppendRowGroup(), {1, 1}, {-1.0, 2.0});
    writer->Close();

    const std::string serialized = writer->metadata()->SerializeToString();
    format::FileMetaData thrift_metadata;
    ThriftDeserializer(default_reader_properties())
        .DeserializeMessage(reinterpret_cast<const uint8_t*>(serialized.data()),
                            static_cast<int64_t>(serialized.size()), &thrift_metadata);
    const auto& statistics =
        thrift_metadata.row_groups[0].columns[0].meta_data.statistics;
    const bool type_defined = order == ColumnOrder::TYPE_DEFINED_ORDER;
    EXPECT_EQ(type_defined, statistics.__isset.min);
    EXPECT_EQ(type_defined, statistics.__isset.max);
    ASSERT_TRUE(statistics.__isset.min_value);
    ASSERT_TRUE(statistics.__isset.max_value);
    EXPECT_EQ(EncodeFloatBits(-1.0), statistics.min_value);
    EXPECT_EQ(EncodeFloatBits(2.0), statistics.max_value);
    if (type_defined) {
      EXPECT_EQ(EncodeFloatBits(-1.0), statistics.min);
      EXPECT_EQ(EncodeFloatBits(2.0), statistics.max);
    }
  }
}

TEST(TestFileWriter, AppendRowGroupsRejectsMissingColumnOrders) {
  // A footer without column_orders (UNDEFINED) does not equal a TYPE_DEFINED one.
  auto leaf = std::static_pointer_cast<PrimitiveNode>(schema::Int64("i"));
  auto sink = CreateOutputStream();
  auto writer = ParquetFileWriter::Open(
      sink, std::static_pointer_cast<GroupNode>(
                GroupNode::Make("schema", Repetition::REQUIRED, {leaf})));
  WriteFloatRows<Int64Type>(writer->AppendRowGroup(), {1}, {1});
  writer->Close();
  auto type_defined = writer->metadata();
  ASSERT_EQ(ColumnOrder::TYPE_DEFINED_ORDER,
            type_defined->schema()->Column(0)->column_order().get_order());

  const std::string serialized = type_defined->SerializeToString();
  format::FileMetaData thrift_metadata;
  ThriftDeserializer(default_reader_properties())
      .DeserializeMessage(reinterpret_cast<const uint8_t*>(serialized.data()),
                          static_cast<int64_t>(serialized.size()), &thrift_metadata);
  thrift_metadata.column_orders.clear();
  thrift_metadata.__isset.column_orders = false;
  const std::string legacy_serialized{
      ThriftSerializer().SerializeToString(&thrift_metadata)};
  auto legacy = FileMetaData::Make(legacy_serialized.data(),
                                   static_cast<int64_t>(legacy_serialized.size()));
  ASSERT_EQ(ColumnOrder::UNDEFINED,
            legacy->schema()->Column(0)->column_order().get_order());

  EXPECT_THROW_THAT([&]() { type_defined->AppendRowGroups(*legacy); }, ParquetException,
                    ::testing::Property(
                        &ParquetException::what,
                        ::testing::HasSubstr("AppendRowGroups requires equal schemas.")));
}

}  // namespace test

}  // namespace parquet
