// Reproducible microbenchmark for VectorIndex::search (local memory recall).
// Build/run from the repo root after configuring, e.g.:
//   c++ -O2 -std=c++17 scripts/bench-vector-index.cpp -Isrc \
//       $(pkg-config --cflags --libs Qt6Core) -o /tmp/bench-vi && /tmp/bench-vi
// Reports per-query ms for the current search(). Compare against the pre-change
// implementation to quantify a change; outputs must remain bit-identical (see
// tests/soma-memory.cpp search_equivalence_checks).
#include "soma/vector-index.hpp"
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <cstdio>
#include <vector>

int main(int argc, char **argv)
{
	const int N = argc > 1 ? atoi(argv[1]) : 128;
	const int D = argc > 2 ? atoi(argv[2]) : 768;
	const int Q = argc > 3 ? atoi(argv[3]) : 3000;
	QTemporaryDir storage;
	const QString space(64, 'a');
	soma::VectorIndex index(storage.path(), space);
	std::vector<QJsonArray> seeds;
	for (int i = 0; i < N; ++i) {
		QJsonArray v;
		double s = 0;
		for (int d = 0; d < D; ++d) {
			const double x = ((i * 31 + d * 17) % 1000) / 500.0 - 1.0;
			v.append(x);
			s += x * x;
		}
		const double inv = 1.0 / std::sqrt(s);
		for (qsizetype d2 = 0; d2 < v.size(); ++d2)
			v[d2] = v[d2].toDouble() * inv;
		seeds.push_back(v);
	}
	for (int i = 0; i < N; ++i)
		if (index.put("text", "s" + QString::number(i), "n" + QString::number(i), seeds[i]).isEmpty())
			return 2;
	std::vector<QJsonArray> queries;
	queries.reserve(Q);
	for (int i = 0; i < Q; ++i) {
		QJsonArray v;
		const int src = i % N;
		double s = 0;
		for (int d = 0; d < D; ++d) {
			const double x = seeds[src][d].toDouble() * 0.9 + ((i * 7 + d * 3) % 1000) / 1000.0;
			v.append(x);
			s += x * x;
		}
		const double inv = 1.0 / std::sqrt(s);
		for (qsizetype d2 = 0; d2 < v.size(); ++d2)
			v[d2] = v[d2].toDouble() * inv;
		queries.push_back(v);
	}
	for (int i = 0; i < 200; ++i) // warm
		index.search(queries[i]);
	QElapsedTimer t;
	t.start();
	qsizetype hits = 0;
	for (int i = 0; i < Q; ++i)
		if (auto h = index.search(queries[i]))
			hits += h->size();
	const double ms = t.restart() / Q;
	std::printf("N=%d D=%d Q=%d search_ms_per_query=%.4f hits=%lld\n", N, D, Q, ms, (long long)hits);
	return 0;
}
